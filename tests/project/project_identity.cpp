// =====================================================================
//  tests/project/project_identity.cpp — project ids and id retirement
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  What a reference from another project depends on:
//   - a project has a stable identity (a UUID in the manifest) that
//     survives a reload, is assigned to a project saved before ids
//     existed, changes for a copy (Save As elsewhere) and does not change
//     for a save over itself or a recovered project;
//   - a feature or sketch id, once used, is never handed out again.
//     Before, ids were "highest plus one", so deleting the newest sketch
//     and drawing another gave the new one the deleted one's id, and a
//     reference elsewhere silently moved to unrelated geometry.
#include <hobbycad/project.h>
#include <hobbycad/project_session.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace hobbycad;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

static SketchData mk(const char* name) {
    SketchData s; s.name = name;
    SketchEntityData e; e.type = sketch::EntityType::Line;
    e.points = { {0.0, 0.0}, {10.0, 0.0} };
    s.entities.push_back(e);
    return s;
}

/// Version 4, RFC 4122 variant, lower-case 8-4-4-4-12.
static bool isUuid4(const std::string& s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return false; continue; }
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return s[14] == '4' && (s[19] == '8' || s[19] == '9' || s[19] == 'a' || s[19] == 'b');
}

static std::string manifestPath(const std::string& dir) {
    return dir + "/" + fs::path(dir).filename().string() + ".hcad";
}

static std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream ss; ss << in.rdbuf();
    return ss.str();
}

/// Remove one top-level `"key": value,` line from a manifest, as a project
/// written before the key existed would lack it.
static bool dropManifestKey(const std::string& dir, const std::string& key) {
    const std::string path = manifestPath(dir);
    std::istringstream in(readFile(path));
    std::string line, out;
    bool dropped = false;
    while (std::getline(in, line)) {
        if (line.find("\"" + key + "\"") != std::string::npos) { dropped = true; continue; }
        out += line + "\n";
    }
    std::ofstream(path, std::ios::trunc) << out;
    return dropped;
}

/// Set a top-level integer key in a manifest, as a hand edit would.
static bool setManifestInt(const std::string& dir, const std::string& key, int value) {
    const std::string path = manifestPath(dir);
    std::istringstream in(readFile(path));
    std::string line, out;
    bool set = false;
    while (std::getline(in, line)) {
        const std::size_t at = line.find("\"" + key + "\"");
        if (at != std::string::npos) {
            const bool comma = !line.empty() && line.back() == ',';
            line = line.substr(0, at) + "\"" + key + "\": " + std::to_string(value)
                   + (comma ? "," : "");
            set = true;
        }
        out += line + "\n";
    }
    std::ofstream(path, std::ios::trunc) << out;
    return set;
}

int main(int argc, char** argv) {
    const std::string base = argc > 1 ? argv[1] : "/tmp/hobbycad_project_identity";
    fs::remove_all(base);
    fs::create_directories(base);
    std::string err;

    // ---- A: the project id ---------------------------------------------
    std::printf("project identity\n");
    const std::string dirA = base + "/A";
    std::string idA;
    {
        Project p;
        p.addSketch(mk("First"));
        check(p.projectId().empty(), "a project never saved has no id yet");
        check(p.save(dirA, &err), "save");
        idA = p.projectId();
        check(isUuid4(idA), "the first save gives it a version 4 UUID");
        check(readFile(manifestPath(dirA)).find(idA) != std::string::npos,
              "and the manifest records it");
    }
    {
        Project p;
        check(p.load(dirA, &err) && p.projectId() == idA, "the id survives a reload");
        check(p.saveAs(dirA, &err) && p.projectId() == idA,
              "saving over itself keeps the id");
        check(p.saveAs("", &err) && p.projectId() == idA,
              "and so does a save with no new location");
    }
    {
        Project q;
        q.addSketch(mk("Other"));
        check(q.save(base + "/Q", &err) && q.projectId() != idA,
              "two projects get different ids");
    }

    const std::string dirCopy = base + "/Copy";
    {
        Project p;
        check(p.load(dirA, &err), "load the original");
        check(p.saveAs(dirCopy, &err), "save it as a copy elsewhere");
        check(isUuid4(p.projectId()) && p.projectId() != idA,
              "the copy gets its own id");
        Project original;
        check(original.load(dirA, &err) && original.projectId() == idA,
              "and the original keeps its own on disk");
    }
    {
        // A save that fails must not leave the project believing it is a copy.
        Project p;
        check(p.load(dirA, &err), "load again");
        const std::string blocker = base + "/not-a-folder";
        std::ofstream(blocker) << "x";
        check(!p.saveAs(blocker + "/inside", &err), "a save that cannot be written fails");
        check(p.projectId() == idA, "and leaves the id as it was");
    }
    {
        // A project written before ids existed.
        const std::string dirOld = base + "/Old";
        Project p;
        p.addSketch(mk("Old"));
        check(p.save(dirOld, &err), "save a project to age");
        check(dropManifestKey(dirOld, "project_id"), "remove its id, as an older file has none");
        Project old;
        check(old.load(dirOld, &err) && isUuid4(old.projectId()),
              "loading an older project gives it an id");
        const std::string assigned = old.projectId();
        check(old.save({}, &err), "save it in place");
        Project again;
        check(again.load(dirOld, &err) && again.projectId() == assigned,
              "and the id it was given is the one written");
    }
    {
        // A recovery copy: its home is not the recovery folder.
        const std::string recovery = base + "/recovery/session";
        Project live;
        check(live.load(dirA, &err) && live.save(recovery, &err),
              "an emergency save keeps the id (plain save)");
        check(live.projectId() == idA, "even into another folder");
        Project recovered;
        check(recovered.load(recovery, &err) && recovered.projectId() == idA,
              "the recovery copy carries the project's id");
        recovered.forgetLocation();
        check(recovered.isNew(), "forgetLocation leaves it with no home, so Save asks where");
        check(recovered.saveAs(base + "/Restored", &err) && recovered.projectId() == idA,
              "and saving it to its real place keeps the id");
    }
    {
        // The session's Save As, used by both front ends.
        Project p;
        check(p.load(dirA, &err), "load for the session");
        ProjectSession s(p);
        check(s.saveAs(base + "/SessionCopy", &err) && p.projectId() != idA,
              "ProjectSession::saveAs makes a copy elsewhere a new project");
    }

    // ---- B: ids are never reused -----------------------------------------
    std::printf("id retirement\n");
    const std::string dirB = base + "/B";
    {
        Project p;
        p.addSketch(mk("One"));
        p.addSketch(mk("Two"));
        p.addSketch(mk("Three"));
        check(p.sketches()[2].id == 3, "three sketches take ids 1 to 3");
        p.removeSketch(2);
        p.addSketch(mk("Four"));
        check(p.sketches()[2].id == 4, "deleting the newest does not free its id");
        p.removeSketch(2);
        check(p.save(dirB, &err), "save after deleting it again");
        check(readFile(manifestPath(dirB)).find("\"next_feature_id\"") != std::string::npos,
              "the manifest records the next id");
    }
    {
        Project p;
        check(p.load(dirB, &err), "reload");
        check(p.nextFeatureId() == 5, "the retired ids stay retired across a reload");
        p.addSketch(mk("Five"));
        check(p.sketches().back().id == 5, "so the next sketch is 5, not 3 or 4");
    }
    {
        // A hand-edited floor below an id in use cannot hand that id out.
        check(setManifestInt(dirB, "next_feature_id", 1), "lower the floor by hand");
        Project p;
        check(p.load(dirB, &err) && p.nextFeatureId() == 3,
              "the next id is still past every id in use");
    }
    {
        // Sketches and features share one id space, through one allocator.
        Project p;
        ProjectSession s(p);
        FeatureData f; f.id = 10; f.type = FeatureType::Extrude; f.name = "E";
        p.setFeatures({f});
        p.addSketch(mk("After"));
        check(p.sketches().back().id == 11, "a new sketch's id is past every feature's");
        check(s.nextFeatureId() == p.nextFeatureId(), "the session and the project agree");
        p.setFeatures({});
        p.removeSketch(0);
        check(s.nextFeatureId() == 12, "and neither reuses an id after both are gone");
    }
    {
        // A draft written by Save, never stored, still spends its id: it is
        // on disk, so something may refer to it.
        Project p;
        ProjectSession s(p);
        SketchDraft d = s.beginSketch(SketchPlane::XY);
        d.sketch.entities = mk("Draft").entities;
        const int draftId = d.sketch.id;
        check(s.save(base + "/Draft", &err, &d), "save with a sketch open");
        check(p.sketches().empty(), "the draft is written, not stored");
        check(p.nextFeatureId() > draftId, "but its id is retired");
    }

    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
