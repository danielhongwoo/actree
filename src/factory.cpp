#include "actree/factory.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "actree/control_nodes.h"
#include "actree/decorator_nodes.h"
#include "yyjson.h"

namespace actree {
namespace {
// Max depth of the expanded tree (named trees inlined) and of an include chain;
// bounds stack use at build and tick time.
constexpr int kMaxTreeDepth = 1000;

constexpr const char* kSubTreeId = "SubTree";

// A JSON string or object key, length-aware (it may hold an embedded NUL).
std::string textOf(yyjson_val* v) {
  return {yyjson_get_str(v), yyjson_get_len(v)};
}

// The document is read with YYJSON_READ_NUMBER_AS_RAW, so a number arrives as
// the text written in the document and is kept as is (no precision loss).
std::string jsonScalarToString(yyjson_val* v) {
  if (yyjson_is_str(v)) {
    return textOf(v);
  }
  if (yyjson_is_bool(v)) {
    return yyjson_get_bool(v) ? "true" : "false";
  }
  if (yyjson_is_raw(v)) {
    return {yyjson_get_raw(v), yyjson_get_len(v)};
  }
  throw RuntimeError("port value must be a string, number or bool");
}

std::string quoted(const std::string& field) { return '"' + field + '"'; }

// Returns the field's value, or null when the field is absent. A field of the
// wrong JSON type is an error, never ignored.
yyjson_val* optionalField(yyjson_val* obj, const char* field,
                          bool (*is_type)(yyjson_val*), const char* type_name) {
  yyjson_val* value = yyjson_obj_get(obj, field);
  if (value != nullptr && !is_type(value)) {
    throw RuntimeError("field " + quoted(field) + " must be " + type_name);
  }
  return value;
}

void parsePortMap(yyjson_val* obj, const char* field, PortsRemapping& out) {
  size_t idx = 0;
  size_t max = 0;
  yyjson_val* key = nullptr;
  yyjson_val* value = nullptr;
  yyjson_obj_foreach(obj, idx, max, key, value) {
    if (!out.emplace(textOf(key), jsonScalarToString(value)).second) {
      throw RuntimeError("duplicate key " + quoted(textOf(key)) + " in " +
                         quoted(field));
    }
  }
}

// Rejects a repeated field and a field the format does not define for this
// kind of node: `id`/`remap` belong to a SubTree node only, `ports`/`children`
// to every other node.
void checkNodeFields(yyjson_val* node, const std::string& type) {
  const bool is_subtree = type == kSubTreeId;
  std::set<std::string> seen;
  size_t idx = 0;
  size_t max = 0;
  yyjson_val* key = nullptr;
  yyjson_val* value = nullptr;
  yyjson_obj_foreach(node, idx, max, key, value) {
    const std::string field = textOf(key);
    if (!seen.insert(field).second) {
      throw RuntimeError("duplicate field " + quoted(field) + " in node [" +
                         type + "]");
    }
    if (field == "type" || field == "name") {
      continue;
    }
    const bool subtree_only = field == "id" || field == "remap";
    const bool other_only = field == "ports" || field == "children";
    if (!subtree_only && !other_only) {
      throw RuntimeError("unknown field " + quoted(field) + " in node [" +
                         type + "]");
    }
    if (subtree_only && !is_subtree) {
      throw RuntimeError("field " + quoted(field) +
                         " is only allowed in a SubTree node, not in node [" +
                         type + "]");
    }
    if (other_only && is_subtree) {
      throw RuntimeError("field " + quoted(field) +
                         " is not allowed in a SubTree node");
    }
  }
}

std::string maxDepthError() {
  return "tree exceeds the maximum depth of " + std::to_string(kMaxTreeDepth);
}

// `depth` is the node's nesting depth within its tree (0 for the tree's root);
// bounding it here keeps a deeply nested document from exhausting the stack.
NodeDef jsonToNodeDef(yyjson_val* node, int depth = 0) {
  if (depth > kMaxTreeDepth) {
    throw RuntimeError(maxDepthError());
  }
  if (!yyjson_is_obj(node)) {
    throw RuntimeError("a tree node must be a JSON object");
  }
  if (yyjson_obj_get(node, "include") != nullptr) {
    throw RuntimeError(
        R"("include" is only valid at the document top level, not in a node)");
  }
  NodeDef def;
  yyjson_val* type = yyjson_obj_get(node, "type");
  if (!yyjson_is_str(type)) {
    throw RuntimeError("a tree node requires a string field \"type\"");
  }
  def.type = textOf(type);
  checkNodeFields(node, def.type);

  if (yyjson_val* name =
          optionalField(node, "name", yyjson_is_str, "a string")) {
    def.name = textOf(name);
  }
  if (yyjson_val* ports =
          optionalField(node, "ports", yyjson_is_obj, "an object")) {
    parsePortMap(ports, "ports", def.ports);
  }
  if (yyjson_val* id = optionalField(node, "id", yyjson_is_str, "a string")) {
    def.subtree_id = textOf(id);
  } else if (def.type == kSubTreeId) {
    throw RuntimeError("a SubTree node requires a string field \"id\"");
  }
  if (yyjson_val* remap =
          optionalField(node, "remap", yyjson_is_obj, "an object")) {
    parsePortMap(remap, "remap", def.remap);
  }
  if (yyjson_val* children =
          optionalField(node, "children", yyjson_is_arr, "an array")) {
    size_t idx = 0;
    size_t max = 0;
    yyjson_val* child = nullptr;
    yyjson_arr_foreach(children, idx, max, child) {
      def.children.push_back(jsonToNodeDef(child, depth + 1));
    }
  }
  return def;
}

// Translates a boundary remap ("{key}" -> parent key, otherwise a literal) into
// the blackboard's scope bindings.
std::unordered_map<std::string, ScopeBinding> toScopeBindings(
    const PortsRemapping& remap) {
  std::unordered_map<std::string, ScopeBinding> bindings;
  for (const auto& [child_key, value] : remap) {
    ScopeBinding binding;
    if (TreeNode::isBlackboardPointer(value)) {
      binding.kind = ScopeBinding::Kind::ParentKey;
      binding.value = TreeNode::stripBlackboardPointer(value);
    } else {
      binding.kind = ScopeBinding::Kind::Literal;
      binding.value = value;
    }
    bindings[child_key] = binding;
  }
  return bindings;
}

// Rejects a repeated field and a field other than `root`/`trees`/`include` at
// the top level of a document.
void checkDocumentFields(yyjson_val* document) {
  std::set<std::string> seen;
  size_t idx = 0;
  size_t max = 0;
  yyjson_val* key = nullptr;
  yyjson_val* value = nullptr;
  yyjson_obj_foreach(document, idx, max, key, value) {
    const std::string field = textOf(key);
    if (!seen.insert(field).second) {
      throw RuntimeError("duplicate field " + quoted(field) +
                         " at the document top level");
    }
    if (field != "root" && field != "trees" && field != "include") {
      throw RuntimeError("unknown field " + quoted(field) +
                         " at the document top level");
    }
  }
}

namespace fs = std::filesystem;

// The top-level pieces of one JSON document, copied out of the yyjson doc.
struct RawDocument {
  std::unordered_map<std::string, NodeDef> trees;
  std::vector<std::string> includes;
  bool has_trees = false;
  bool has_root_key = false;
  bool root_is_string = false;
  std::string root_string;
  NodeDef root_inline;  // the inline root node: set for an object root, or on
                        // the bare single-tree form (is_bare_node)
  bool is_bare_node = false;  // no trees/include/root key: the doc is a node
};

RawDocument parseRawDocument(const std::string& text) {
  // yyjson_read_opts takes a mutable buffer (left unmodified without in-situ).
  std::string buffer = text;
  yyjson_read_err err;
  std::unique_ptr<yyjson_doc, void (*)(yyjson_doc*)> doc(
      yyjson_read_opts(buffer.data(), buffer.size(), YYJSON_READ_NUMBER_AS_RAW,
                       nullptr, &err),
      &yyjson_doc_free);
  if (!doc) {
    throw RuntimeError("JSON parse error: " + std::string(err.msg) +
                       " at byte " + std::to_string(err.pos));
  }
  yyjson_val* document = yyjson_doc_get_root(doc.get());
  RawDocument raw;

  // Bare single-tree form: a top-level object with none of the document
  // fields is itself the root node.
  if (yyjson_obj_get(document, "root") == nullptr &&
      yyjson_obj_get(document, "trees") == nullptr &&
      yyjson_obj_get(document, "include") == nullptr) {
    raw.is_bare_node = true;
    raw.root_inline = jsonToNodeDef(document);
    return raw;
  }
  checkDocumentFields(document);

  if (yyjson_val* trees =
          optionalField(document, "trees", yyjson_is_obj, "an object")) {
    raw.has_trees = true;
    size_t idx = 0;
    size_t max = 0;
    yyjson_val* name = nullptr;
    yyjson_val* node = nullptr;
    yyjson_obj_foreach(trees, idx, max, name, node) {
      if (!raw.trees.emplace(textOf(name), jsonToNodeDef(node)).second) {
        throw RuntimeError("duplicate tree name [" + textOf(name) +
                           "] within one document");
      }
    }
  }

  if (yyjson_val* inc = yyjson_obj_get(document, "include"); inc != nullptr) {
    if (!yyjson_is_arr(inc)) {
      throw RuntimeError(R"("include" must be an array of reference strings)");
    }
    size_t idx = 0;
    size_t max = 0;
    yyjson_val* entry = nullptr;
    yyjson_arr_foreach(inc, idx, max, entry) {
      if (!yyjson_is_str(entry)) {
        throw RuntimeError(R"("include" entries must be strings)");
      }
      raw.includes.push_back(textOf(entry));
    }
  }

  if (yyjson_val* root = yyjson_obj_get(document, "root"); root != nullptr) {
    raw.has_root_key = true;
    if (yyjson_is_str(root)) {
      raw.root_is_string = true;
      raw.root_string = textOf(root);
    } else if (yyjson_is_obj(root)) {
      raw.root_inline = jsonToNodeDef(root);
    } else {
      throw RuntimeError(R"("root" must be a string naming a tree, or a node)");
    }
  }
  return raw;
}

// Error-message builders. Kept out of the merge loops so the string
// concatenation runs only on the throw path.
// codeql[cpp/unused-static-function] false positive: mergeDocument() calls it
std::string duplicateTreeNameError(const std::string& name) {
  return "duplicate tree name [" + name + "] defined in more than one document";
}
std::string includeCycleError(const std::string& id) {
  return "include cycle detected at [" + id + "]";
}
std::string includeResolveError(const std::string& ref, const std::string& from,
                                const std::string& reason) {
  return "cannot resolve include [" + ref + "] from [" + from + "]: " + reason;
}
std::string emptyDocumentIdError(const std::string& ref) {
  return "resolver returned an empty document id for include [" + ref + "]";
}

// Merges one document's named trees into `merged` and follows its `include`
// references. Documents are keyed by identity: `done` deduplicates (a diamond
// is merged once), `path` is the current include chain for cycle detection.
// A tree name already in `merged` comes from a distinct document -> duplicate.
void mergeDocument(const std::string& id, const RawDocument& raw,
                   const SourceResolver* resolver,
                   std::unordered_map<std::string, NodeDef>& merged,
                   std::set<std::string>& done, std::set<std::string>& path) {
  path.insert(id);
  if (path.size() > static_cast<size_t>(kMaxTreeDepth)) {
    throw RuntimeError("include chain exceeds the maximum depth of " +
                       std::to_string(kMaxTreeDepth));
  }

  for (const auto& [name, def] : raw.trees) {
    if (merged.count(name) != 0) {
      throw RuntimeError(duplicateTreeNameError(name));
    }
    merged.emplace(name, def);
  }

  for (const auto& ref : raw.includes) {
    if (resolver == nullptr) {
      throw RuntimeError(
          "a document declaring \"include\" requires a resolver "
          "(use createTreeFromFile, or createTreeFromJson / "
          "parseDefinitionFromJson with a resolver)");
    }
    Result<ResolvedDocument> resolved = (*resolver)(ref, id);
    if (!resolved) {
      throw RuntimeError(includeResolveError(ref, id, resolved.error()));
    }
    const std::string& child_id = resolved.value().id;
    if (child_id.empty()) {
      // The empty id is reserved for the in-memory entry document.
      throw RuntimeError(emptyDocumentIdError(ref));
    }
    if (path.count(child_id) != 0) {
      throw RuntimeError(includeCycleError(child_id));
    }
    if (done.count(child_id) != 0) {
      continue;  // same document already merged (diamond dedup)
    }
    RawDocument child = parseRawDocument(resolved.value().text);
    mergeDocument(child_id, child, resolver, merged, done, path);
  }

  path.erase(id);
  done.insert(id);
}

// Parses the entry document, follows its includes, and returns the merged set
// with the entry document's root selected. `entry_id` is the entry document's
// identity (empty on the in-memory path). A null `resolver` rejects `include`.
TreeSet composeDefinition(const std::string& entry_text,
                          const std::string& entry_id,
                          const SourceResolver* resolver) {
  RawDocument entry = parseRawDocument(entry_text);

  std::unordered_map<std::string, NodeDef> merged;
  std::set<std::string> done;
  std::set<std::string> path;
  mergeDocument(entry_id, entry, resolver, merged, done, path);

  TreeSet set;
  // The named-trees form: with a local `trees` table, root must name a tree (an
  // inline root alongside `trees` is rejected).
  if (entry.has_trees && (!entry.has_root_key || !entry.root_is_string)) {
    throw RuntimeError(
        R"(with "trees", "root" must be a string naming a tree)");
  }
  if (entry.has_root_key && entry.root_is_string) {
    auto it = merged.find(entry.root_string);
    if (it == merged.end()) {
      throw RuntimeError("root names an unknown tree [" + entry.root_string +
                         "]");
    }
    set.root = it->second;
  } else if ((entry.has_root_key && !entry.root_is_string) ||
             entry.is_bare_node) {
    set.root = entry.root_inline;  // inline-object root, or the bare form
  } else {
    throw RuntimeError(R"(the entry document must declare a "root")");
  }
  set.trees = std::move(merged);
  return set;
}

// Return-based, so an unreadable file is a resolver failure (with ref/referrer
// context), not an exception.
Result<std::string> readFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) {
    return Result<std::string>::failure("cannot open file [" + p.string() +
                                        "]");
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// True if `p` lies within directory `root` (root itself counts as within; a
// sibling or parent does not). `p` and `root` must be in the same form
// (both normalized, or both canonical) for the lexical comparison to hold.
bool isWithin(const fs::path& root, const fs::path& p) {
  fs::path rel = p.lexically_relative(root);
  return !rel.empty() && *rel.begin() != "..";
}

// A filesystem SourceResolver confined to `root_dir`: a reference is resolved
// relative to the referring file's directory, lexically normalized, checked
// against the root, then weakly canonicalized (symlinks on existing components
// resolved) to form the identity. A missing target surfaces as a read failure.
SourceResolver makeFilesystemResolver(const fs::path& root_dir) {
  // Only bad_alloc or a weakly_canonical OS error can escape; the public
  // parse functions catch it into a failure Result: a false positive.
  // NOLINTNEXTLINE(bugprone-exception-escape)
  return [root_dir](const std::string& ref,
                    const std::string& from) -> Result<ResolvedDocument> {
    fs::path ref_path(ref);
    if (ref_path.is_absolute()) {
      return Result<ResolvedDocument>::failure(
          "absolute include reference not allowed: [" + ref + "]");
    }
    fs::path normalized =
        (fs::path(from).parent_path() / ref_path).lexically_normal();
    if (!isWithin(root_dir, normalized)) {
      return Result<ResolvedDocument>::failure(
          "include [" + ref + "] escapes the allowed directory");
    }
    // Throws only on an OS error; a missing target fails in readFile below.
    fs::path canon = fs::weakly_canonical(normalized);
    if (!isWithin(root_dir, canon)) {
      return Result<ResolvedDocument>::failure(
          "include [" + ref + "] escapes the allowed directory via a symlink");
    }
    Result<std::string> text = readFile(canon);
    if (!text) {
      return Result<ResolvedDocument>::failure(text.error());
    }
    return ResolvedDocument{canon.string(), std::move(text.value())};
  };
}
}  // namespace

namespace {
// A NodeDef has no "absent field", so a field a SubTree must not have is one
// with a non-empty value.
void checkSubTreeDef(const NodeDef& def) {
  if (def.subtree_id.empty()) {
    throw RuntimeError("SubTree requires a non-empty \"id\"");
  }
  if (!def.children.empty()) {
    throw RuntimeError("SubTree [" + def.subtree_id +
                       "] must not declare children");
  }
  if (!def.ports.empty()) {
    throw RuntimeError("SubTree [" + def.subtree_id +
                       "] must not declare ports");
  }
}
}  // namespace

ActionTreeFactory::ActionTreeFactory() {
  // Control nodes
  registerNodeType<SequenceNode>("Sequence");
  registerNodeType<SequenceWithMemoryNode>("SequenceWithMemory");
  registerNodeType<FallbackNode>("Fallback");
  registerNodeType<ReactiveSequenceNode>("ReactiveSequence");
  registerNodeType<ReactiveFallbackNode>("ReactiveFallback");
  registerNodeType<ParallelNode>("Parallel");
  registerNodeType<ParallelAllNode>("ParallelAll");
  registerNodeType<IfThenElseNode>("IfThenElse");
  registerNodeType<WhileDoElseNode>("WhileDoElse");
  registerNodeType<SwitchNode>("Switch");
  registerNodeType<TryCatchNode>("TryCatch");

  // Decorator nodes
  // SubTree is registered so its ID is taken like any built-in (a second
  // registration is rejected); buildRecursive() expands it without the builder.
  registerNodeType<SubTreeNode>(kSubTreeId);
  registerNodeType<InverterNode>("Inverter");
  registerNodeType<ForceSuccessNode>("ForceSuccess");
  registerNodeType<ForceFailureNode>("ForceFailure");
  registerNodeType<KeepRunningUntilFailureNode>("KeepRunningUntilFailure");
  registerNodeType<RunOnceNode>("RunOnce");
  registerNodeType<RepeatNode>("Repeat");
  registerNodeType<RetryNode>("RetryUntilSuccessful");
  registerNodeType<TimeoutNode>("Timeout");
  registerNodeType<DelayNode>("Delay");

  // Action nodes
  registerNodeType<SetBlackboardNode>("SetBlackboard");
}

void ActionTreeFactory::registerBuilder(const std::string& id,
                                        Builder builder) {
  if (builders_.count(id) != 0) {
    throw LogicError("node type already registered: [" + id + "]");
  }
  builders_[id] = std::move(builder);
}

TreeNode* ActionTreeFactory::buildRecursive(const NodeDef& def, Tree& tree,
                                            const Blackboard::Ptr& blackboard,
                                            BuildContext ctx) {
  if (ctx.depth > kMaxTreeDepth) {
    throw RuntimeError(maxDepthError());
  }

  // A SubTree expands a named tree into a fresh child scope and acts as a
  // transparent passthrough over the expanded body.
  if (def.type == kSubTreeId) {
    checkSubTreeDef(def);
    auto tree_it = ctx.trees.find(def.subtree_id);
    if (tree_it == ctx.trees.end()) {
      throw RuntimeError("SubTree references unknown tree [" + def.subtree_id +
                         "]");
    }
    if (ctx.active_subtrees.count(def.subtree_id) != 0) {
      throw RuntimeError("SubTree cycle detected at [" + def.subtree_id + "]");
    }

    Blackboard::Ptr child_bb =
        Blackboard::createChild(blackboard, toScopeBindings(def.remap));

    NodeConfig config;
    config.blackboard =
        blackboard;  // the SubTree node lives in the parent scope
    std::string instance_name = def.name.empty() ? def.subtree_id : def.name;
    auto node = std::make_unique<SubTreeNode>(instance_name, config);
    node->setRegistrationId(kSubTreeId);
    auto* sub = static_cast<SubTreeNode*>(tree.own(std::move(node)));

    ctx.active_subtrees.insert(def.subtree_id);
    BuildContext body_ctx{ctx.trees, ctx.active_subtrees, ctx.depth + 1};
    sub->setChild(buildRecursive(tree_it->second, tree, child_bb, body_ctx));
    ctx.active_subtrees.erase(def.subtree_id);
    return sub;
  }

  auto it = builders_.find(def.type);
  if (it == builders_.end()) {
    throw RuntimeError("no node type registered with ID [" + def.type + "]");
  }
  if (!def.subtree_id.empty() || !def.remap.empty()) {
    throw RuntimeError("node [" + def.type +
                       "] is not a SubTree and must not declare a subtree id "
                       "or a remap");
  }

  NodeConfig config;
  config.blackboard = blackboard;
  config.ports = def.ports;

  std::string instance_name = def.name.empty() ? def.type : def.name;
  std::unique_ptr<TreeNode> node = it->second(instance_name, config);
  node->setRegistrationId(def.type);

  TreeNode* raw = tree.own(std::move(node));

  BuildContext child_ctx{ctx.trees, ctx.active_subtrees, ctx.depth + 1};
  switch (raw->category()) {
    case NodeCategory::Leaf:
      if (!def.children.empty()) {
        throw LogicError("leaf node [" + def.type + "] must have no children");
      }
      break;
    case NodeCategory::Decorator: {
      if (def.children.size() != 1) {
        throw LogicError("decorator [" + def.type +
                         "] must have exactly 1 child");
      }
      auto* dec = static_cast<DecoratorNode*>(raw);
      dec->setChild(
          buildRecursive(def.children[0], tree, blackboard, child_ctx));
      break;
    }
    case NodeCategory::Control: {
      auto* ctrl = static_cast<ControlNode*>(raw);
      size_t n = def.children.size();
      if (n < ctrl->minChildren() || n > ctrl->maxChildren()) {
        throw LogicError("control node [" + def.type + "] has " +
                         std::to_string(n) +
                         " children, outside its allowed range");
      }
      for (const auto& child : def.children) {
        ctrl->addChild(buildRecursive(child, tree, blackboard, child_ctx));
      }
      break;
    }
  }
  return raw;
}

Result<Tree> ActionTreeFactory::createTreeFromDefinition(
    const NodeDef& root, Blackboard::Ptr blackboard) {
  TreeSet set;
  set.root = root;
  return createTreeFromDefinition(set, std::move(blackboard));
}

Result<Tree> ActionTreeFactory::createTreeFromDefinition(
    const TreeSet& trees, Blackboard::Ptr blackboard) {
  if (!blackboard) {
    blackboard = Blackboard::create();
  }
  Tree tree;
  tree.setBlackboard(blackboard);
  // buildRecursive throws on invalid input; the public API is return-based.
  try {
    std::set<std::string> active_subtrees;
    BuildContext ctx{trees.trees, active_subtrees, 0};
    TreeNode* root_node = buildRecursive(trees.root, tree, blackboard, ctx);
    tree.setRoot(root_node);
  } catch (const std::exception& e) {
    return Result<Tree>::failure(e.what());
  }
  return Result<Tree>(std::move(tree));
}

namespace {
// `resolver` may be null: a document that declares `include` is then rejected.
Result<TreeSet> parseJsonText(const std::string& json_text,
                              const SourceResolver* resolver) {
  try {
    return composeDefinition(json_text, /*entry_id=*/"", resolver);
  } catch (const std::exception& e) {
    return Result<TreeSet>::failure(e.what());
  }
}

Result<Tree> buildParsed(ActionTreeFactory& factory, const Result<TreeSet>& def,
                         Blackboard::Ptr blackboard) {
  if (!def) {
    return Result<Tree>::failure(def.error());
  }
  return factory.createTreeFromDefinition(def.value(), std::move(blackboard));
}
}  // namespace

Result<TreeSet> ActionTreeFactory::parseDefinitionFromJson(
    const std::string& json_text) {
  return parseJsonText(json_text, /*resolver=*/nullptr);
}

Result<TreeSet> ActionTreeFactory::parseDefinitionFromJson(
    const std::string& json_text, const SourceResolver& resolver) {
  return parseJsonText(json_text, &resolver);
}

Result<TreeSet> ActionTreeFactory::parseDefinitionFromFile(
    const std::string& path) {
  try {
    // Throws only on an OS error; a missing file fails in readFile below.
    fs::path entry = fs::weakly_canonical(path);
    Result<std::string> text = readFile(entry);
    if (!text) {
      return Result<TreeSet>::failure(text.error());
    }
    SourceResolver resolver = makeFilesystemResolver(entry.parent_path());
    return composeDefinition(text.value(), entry.string(), &resolver);
  } catch (const std::exception& e) {
    return Result<TreeSet>::failure(e.what());
  }
}

Result<Tree> ActionTreeFactory::createTreeFromJson(const std::string& json_text,
                                                   Blackboard::Ptr blackboard) {
  return buildParsed(*this, parseDefinitionFromJson(json_text),
                     std::move(blackboard));
}

Result<Tree> ActionTreeFactory::createTreeFromJson(
    const std::string& json_text, const SourceResolver& resolver,
    Blackboard::Ptr blackboard) {
  return buildParsed(*this, parseDefinitionFromJson(json_text, resolver),
                     std::move(blackboard));
}

Result<Tree> ActionTreeFactory::createTreeFromFile(const std::string& path,
                                                   Blackboard::Ptr blackboard) {
  return buildParsed(*this, parseDefinitionFromFile(path),
                     std::move(blackboard));
}

}  // namespace actree
