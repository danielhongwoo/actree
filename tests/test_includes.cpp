#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>

#include "test_helpers.h"

namespace {

void registerOk(ActionTreeFactory& f) {
  f.registerSimpleAction("ok", [](TreeNode&) { return Status::Success; });
}

// An in-memory resolver: the reference string is the document's logical id, so
// two references to the same name denote the same document (dedup/cycle work by
// name). `from` is unused here.
SourceResolver mapResolver(std::unordered_map<std::string, std::string> docs) {
  return
      [docs = std::move(docs)](const std::string& ref,
                               const std::string&) -> Result<ResolvedDocument> {
        auto it = docs.find(ref);
        if (it == docs.end()) {
          return Result<ResolvedDocument>::failure("no such doc [" + ref + "]");
        }
        return ResolvedDocument{ref, it->second};
      };
}

}  // namespace

// A SubTree in the entry document can reference a tree defined in an included
// document (one flat merged namespace).
TEST(Include, ComposesAcrossDocuments) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r =
      mapResolver({{"lib",
                    R"({ "trees": { "Grasp": { "type": "Sequence",
             "children": [ { "type": "ok" } ] } } })"}});
  const std::string entry = R"({
    "include": ["lib"],
    "root": "Main",
    "trees": { "Main": { "type": "Sequence",
      "children": [ { "type": "SubTree", "id": "Grasp" } ] } }
  })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

// A diamond (entry -> a, b; a -> c, b -> c) merges the shared document c once,
// not as a duplicate.
TEST(Include, DiamondMergesSharedDocumentOnce) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({
      {"a", R"({ "include": ["c"] })"},
      {"b", R"({ "include": ["c"] })"},
      {"c", R"({ "trees": { "Leaf": { "type": "ok" } } })"},
  });
  const std::string entry = R"({
    "include": ["a", "b"],
    "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "Leaf" } }
  })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

// Two distinct documents defining the same tree name is a duplicate error.
TEST(Include, DuplicateNameAcrossDocumentsIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({
      {"x", R"({ "trees": { "Dup": { "type": "ok" } } })"},
      {"y", R"({ "trees": { "Dup": { "type": "ok" } } })"},
  });
  const std::string entry = R"({
    "include": ["x", "y"], "root": "Main",
    "trees": { "Main": { "type": "ok" } }
  })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  EXPECT_FALSE(built.hasValue());
}

// The entry and an included document defining the same tree name conflict.
TEST(Include, DuplicateBetweenEntryAndIncludeIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r =
      mapResolver({{"lib", R"({ "trees": { "Main": { "type": "ok" } } })"}});
  const std::string entry = R"({
    "include": ["lib"], "root": "Main",
    "trees": { "Main": { "type": "ok" } }
  })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

TEST(Include, CycleIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({
      {"a", R"({ "include": ["b"] })"},
      {"b", R"({ "include": ["a"] })"},
  });
  const std::string entry = R"({ "include": ["a"], "root": { "type": "ok" } })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

TEST(Include, DirectSelfIncludeIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({{"a", R"({ "include": ["a"] })"}});
  const std::string entry = R"({ "include": ["a"], "root": { "type": "ok" } })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

// An included document's own `root` is ignored: here it names a nonexistent
// tree, which would error if the root were validated, but it is not used.
TEST(Include, IncludedRootIsIgnored) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({{"lib", R"({ "root": "Nonexistent",
            "trees": { "Grasp": { "type": "ok" } } })"}});
  const std::string entry = R"({
    "include": ["lib"], "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "Grasp" } }
  })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

// A reached document with no named trees (a bare single-tree document) is a
// no-op include.
TEST(Include, ReachedDocumentWithoutTreesIsNoOp) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({{"bare", R"({ "type": "ok" })"}});
  const std::string entry =
      R"({ "include": ["bare"], "root": { "type": "ok" } })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Include, UnresolvableReferenceIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({});  // supplies nothing
  const std::string entry =
      R"({ "include": ["missing"], "root": { "type": "ok" } })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

// An entry document with no root is an error, even when includes supply trees.
TEST(Include, EntryWithoutRootIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r =
      mapResolver({{"lib", R"({ "trees": { "Grasp": { "type": "ok" } } })"}});
  const std::string entry = R"({ "include": ["lib"] })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

// The entry's own top-level includes are resolved with the reference verbatim
// and an empty `from` (the distinguished entry identity) on the in-memory path.
TEST(Include, EntryRefAndFromOnInMemoryPath) {
  std::string captured_ref = "<unset>";
  std::string captured_from = "<unset>";
  SourceResolver r = [&](const std::string& ref, const std::string& from) {
    captured_ref = ref;
    captured_from = from;
    return Result<ResolvedDocument>::failure("stop");
  };
  ActionTreeFactory f;
  f.createTreeFromJson(R"({ "include": ["x"], "root": { "type": "ok" } })", r);
  EXPECT_EQ(captured_ref, "x");  // reference passed verbatim
  EXPECT_EQ(captured_from, "");  // entry's distinguished (empty) identity
}

// `include` is only valid at the document top level; a key inside a node is an
// error, not silently ignored.
TEST(Include, IncludeInsideNodeIsError) {
  ActionTreeFactory f;
  registerOk(f);
  const std::string entry = R"({ "root": { "type": "Sequence",
    "include": ["x"], "children": [ { "type": "ok" } ] } })";
  EXPECT_FALSE(f.createTreeFromJson(entry).hasValue());
}

// A resolver that returns an empty document id (reserved for the entry) is an
// error, rather than silently aliasing the entry and tripping a phantom cycle.
TEST(Include, ResolverEmptyIdIsError) {
  SourceResolver r = [](const std::string&, const std::string&) {
    return Result<ResolvedDocument>(
        ResolvedDocument{"", R"({ "type": "ok" })"});
  };
  ActionTreeFactory f;
  registerOk(f);
  const std::string entry = R"({ "include": ["x"], "root": { "type": "ok" } })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

// "include" must be an array of reference strings: neither a bare string nor a
// non-string entry is accepted.
TEST(Include, MalformedIncludeValueIsError) {
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(
      f.createTreeFromJson(R"({ "include": "lib", "root": { "type": "ok" } })")
          .hasValue());
  EXPECT_FALSE(
      f.createTreeFromJson(R"({ "include": [123], "root": { "type": "ok" } })")
          .hasValue());
}

// A non-cyclic include chain longer than the depth bound is rejected rather
// than recursing without limit. The resolver generates "d0" -> "d1" -> ...
TEST(Include, IncludeChainDepthBoundIsEnforced) {
  SourceResolver r = [](const std::string& ref,
                        const std::string&) -> Result<ResolvedDocument> {
    const std::string next = "d" + std::to_string(std::stoi(ref.substr(1)) + 1);
    return ResolvedDocument{ref, R"({ "include": [")" + next + R"("] })"};
  };
  ActionTreeFactory f;
  registerOk(f);
  const std::string entry =
      R"({ "include": ["d0"], "root": { "type": "ok" } })";
  EXPECT_FALSE(f.createTreeFromJson(entry, r).hasValue());
}

// `"include": []` is equivalent to an absent include: accepted by the
// resolver-less overload.
TEST(Include, EmptyIncludeAllowedWithoutResolver) {
  ActionTreeFactory f;
  registerOk(f);
  Result<Tree> built =
      f.createTreeFromJson(R"({ "include": [], "root": { "type": "ok" } })");
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST(Include, NonEmptyIncludeRejectedWithoutResolver) {
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(
      f.createTreeFromJson(R"({ "include": ["x"], "root": { "type": "ok" } })")
          .hasValue());
}

TEST(Include, ParseWithResolverReturnsMergedSet) {
  SourceResolver r =
      mapResolver({{"lib", R"({ "trees": { "Grasp": { "type": "ok" } } })"}});
  const std::string entry = R"({
    "include": ["lib"], "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "Grasp" } }
  })";
  Result<TreeSet> def = ActionTreeFactory::parseDefinitionFromJson(entry, r);
  ASSERT_TRUE(def.hasValue()) << def.error();
  EXPECT_EQ(def.value().trees.count("Main"), 1U);
  EXPECT_EQ(def.value().trees.count("Grasp"), 1U);
}

// --- Filesystem loader -----------------------------------------------------

class IncludeFile : public ::testing::Test {
 protected:
  std::filesystem::path dir_;

  void SetUp() override {
    // Unique per test name and per run (random_seed), so concurrent runners do
    // not share a directory.
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    dir_ = std::filesystem::temp_directory_path() /
           ("actree_inc_" +
            std::to_string(::testing::UnitTest::GetInstance()->random_seed()) +
            "_" + std::string(info->name()));
    std::filesystem::remove_all(dir_);
    std::filesystem::create_directories(dir_);
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  void write(const std::string& rel, const std::string& content) {
    std::filesystem::path p = dir_ / rel;
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p) << content;
  }
  std::string path(const std::string& rel) { return (dir_ / rel).string(); }
};

TEST_F(IncludeFile, LoadsAndParsesSplitTreeFromFile) {
  write("lib.json",
        R"({ "trees": { "Grasp": { "type": "Sequence",
             "children": [ { "type": "ok" } ] } } })");
  write("main.json", R"({ "include": ["lib.json"], "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "Grasp" } } })");
  ActionTreeFactory f;
  registerOk(f);
  Result<Tree> built = f.createTreeFromFile(path("main.json"));
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);

  // The parse-only entry point follows the same includes.
  Result<TreeSet> def =
      ActionTreeFactory::parseDefinitionFromFile(path("main.json"));
  ASSERT_TRUE(def.hasValue()) << def.error();
  EXPECT_EQ(def.value().trees.count("Grasp"), 1U);
}

// A nested include resolves relative to its referring file, not the entry file:
// main (dir) -> a/mid.json -> leaf.json must find dir/a/leaf.json.
TEST_F(IncludeFile, NestedIncludeResolvesRelativeToReferrer) {
  write("a/leaf.json", R"({ "trees": { "Leaf": { "type": "ok" } } })");
  write("a/mid.json", R"({ "include": ["leaf.json"] })");
  write("main.json", R"({ "include": ["a/mid.json"], "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "Leaf" } } })");
  ActionTreeFactory f;
  registerOk(f);
  Result<Tree> built = f.createTreeFromFile(path("main.json"));
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

TEST_F(IncludeFile, PathTraversalEscapeIsError) {
  write("main.json",
        R"({ "include": ["../escape.json"], "root": { "type": "ok" } })");
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(f.createTreeFromFile(path("main.json")).hasValue());
}

TEST_F(IncludeFile, AbsoluteReferenceIsError) {
  write("main.json",
        R"({ "include": ["/etc/hosts"], "root": { "type": "ok" } })");
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(f.createTreeFromFile(path("main.json")).hasValue());
}

TEST_F(IncludeFile, NonexistentIncludeIsError) {
  write("main.json",
        R"({ "include": ["nope.json"], "root": { "type": "ok" } })");
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(f.createTreeFromFile(path("main.json")).hasValue());
}

TEST_F(IncludeFile, MissingEntryFileIsError) {
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(f.createTreeFromFile(path("does_not_exist.json")).hasValue());
}

// A path through a regular file used as a directory fails, for an include
// reference and for the entry path alike.
TEST_F(IncludeFile, PathThroughNonDirectoryIsError) {
  write("afile.json", R"({ "type": "ok" })");
  write(
      "main.json",
      R"({ "include": ["afile.json/child.json"], "root": { "type": "ok" } })");
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(f.createTreeFromFile(path("main.json")).hasValue());
  EXPECT_FALSE(f.createTreeFromFile(path("afile.json/child.json")).hasValue());
}

// One file reached by two spellings ("leaf.json", "./leaf.json") has one
// canonical identity and merges once; the in-memory tests cannot pin this.
TEST_F(IncludeFile, SameFileViaTwoSpellingsMergesOnce) {
  write("leaf.json", R"({ "trees": { "Leaf": { "type": "ok" } } })");
  write("a.json", R"({ "include": ["leaf.json"] })");
  write("b.json", R"({ "include": ["./leaf.json"] })");
  write("main.json", R"({ "include": ["a.json", "b.json"], "root": "Main",
    "trees": { "Main": { "type": "SubTree", "id": "Leaf" } } })");
  ActionTreeFactory f;
  registerOk(f);
  Result<Tree> built = f.createTreeFromFile(path("main.json"));
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

// A symlink inside the root pointing outside it is rejected; a lexical-only
// check would let it through.
TEST_F(IncludeFile, SymlinkEscapingRootIsError) {
  std::error_code ec;
  const std::filesystem::path outside =
      dir_.parent_path() / (dir_.filename().string() + "_outside.json");
  std::ofstream(outside) << R"({ "trees": { "X": { "type": "ok" } } })";
  std::filesystem::create_symlink(outside, dir_ / "link.json", ec);
  if (ec) {
    std::filesystem::remove(outside, ec);
    GTEST_SKIP() << "symlinks unsupported here: " << ec.message();
  }
  write("main.json",
        R"({ "include": ["link.json"], "root": { "type": "ok" } })");
  ActionTreeFactory f;
  registerOk(f);
  EXPECT_FALSE(f.createTreeFromFile(path("main.json")).hasValue());
  std::filesystem::remove(outside, ec);
}

// An inline `root` with no local `trees` composes with `include`: its SubTree
// resolves against the merged set. (An inline root alongside a local `trees`
// table is rejected: Subtree.RootWithTreesMustNameATree.)
TEST(Include, InlineRootComposesWithIncludedTrees) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r =
      mapResolver({{"lib", R"({ "trees": { "Grasp": { "type": "ok" } } })"}});
  const std::string entry = R"({
    "include": ["lib"],
    "root": { "type": "Sequence", "children": [
      { "type": "ok" }, { "type": "SubTree", "id": "Grasp" } ] }
  })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  ASSERT_TRUE(built.hasValue()) << built.error();
  EXPECT_EQ(built.value().tickOnce(), Status::Success);
}

// A SubTree cycle across two documents (A -> B -> A) is an error naming the
// cycle, not the depth bound.
TEST(Include, SubtreeCycleAcrossDocumentsIsError) {
  ActionTreeFactory f;
  registerOk(f);
  SourceResolver r = mapResolver({
      {"a", R"({ "trees": { "A": { "type": "Sequence", "children": [
              { "type": "ok" }, { "type": "SubTree", "id": "B" } ] } } })"},
      {"b", R"({ "trees": { "B": { "type": "SubTree", "id": "A" } } })"},
  });
  const std::string entry = R"({ "include": ["a", "b"], "root": "A" })";
  Result<Tree> built = f.createTreeFromJson(entry, r);
  ASSERT_FALSE(built.hasValue());
  EXPECT_NE(built.error().find("cycle"), std::string::npos) << built.error();
}

// The resolver-less parseDefinitionFromJson rejects a non-empty `include`,
// saying a resolver is required.
TEST(Include, ParseWithoutResolverRejectsNonEmptyInclude) {
  Result<TreeSet> def = ActionTreeFactory::parseDefinitionFromJson(
      R"({ "include": ["x"], "root": { "type": "ok" } })");
  ASSERT_FALSE(def.hasValue());
  EXPECT_NE(def.error().find("resolver"), std::string::npos) << def.error();
}

// The `from` given to the resolver is the referring file's canonical path,
// observed through the resolution-failure message: the intermediate file for a
// nested include, the entry file for the entry's own include.
TEST_F(IncludeFile, ResolveErrorNamesReferringFileCanonicalPath) {
  write("sub/mid.json", R"({ "include": ["missing.json"] })");
  write("main.json",
        R"({ "include": ["sub/mid.json"], "root": { "type": "ok" } })");
  ActionTreeFactory f;
  registerOk(f);
  Result<Tree> nested = f.createTreeFromFile(path("main.json"));
  ASSERT_FALSE(nested.hasValue());
  const std::string mid =
      std::filesystem::canonical(dir_ / "sub/mid.json").string();
  EXPECT_NE(nested.error().find("[missing.json] from [" + mid + "]"),
            std::string::npos)
      << nested.error();

  write("main2.json",
        R"({ "include": ["gone.json"], "root": { "type": "ok" } })");
  Result<Tree> direct = f.createTreeFromFile(path("main2.json"));
  ASSERT_FALSE(direct.hasValue());
  const std::string main2 =
      std::filesystem::canonical(dir_ / "main2.json").string();
  EXPECT_NE(direct.error().find("[gone.json] from [" + main2 + "]"),
            std::string::npos)
      << direct.error();
}
