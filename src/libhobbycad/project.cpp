// =====================================================================
//  src/libhobbycad/project.cpp — HobbyCAD project container
// =====================================================================

#include <algorithm>
#include "hobbycad/project.h"
#include "hobbycad/parameters.h"
#include "hobbycad/sketch/deform.h"
#include "hobbycad/sketch/parsing.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include "hobbycad/brep_io.h"
#include "hobbycad/format.h"

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#if HOBBYCAD_HAS_QT
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#endif

namespace hobbycad {

namespace {

/// A pattern's deformation method as a file states it. "deform_method" wins
/// when present, empty meaning rigid. A file from before methods existed has
/// only "allow_deformation", which means the kind's built-in method. With
/// neither, the kind's default applies (`defaultOn`: deformed with the
/// built-in, as a radial mirror is).
std::string readDeformMethod(bool hasMethod, const std::string& method, bool hasLegacy,
                             bool legacyOn, sketch::PatternKind kind, bool defaultOn)
{
    if (hasMethod) return method;
    const bool on = hasLegacy ? legacyOn : defaultOn;
    return on ? sketch::builtInDeformMethod(kind) : std::string();
}

}  // namespace

const char* Project::HOBBYCAD_VERSION = "0.1.0";

namespace {

/// A random UUID (RFC 4122, version 4), lower case with hyphens.
std::string newUuid()
{
    std::random_device rd;
    std::mt19937_64 gen((static_cast<std::uint64_t>(rd()) << 32) ^ rd());
    unsigned char b[16];
    for (int i = 0; i < 16; i += 8) {
        const std::uint64_t v = gen();
        for (int k = 0; k < 8; ++k) b[i + k] = static_cast<unsigned char>(v >> (8 * k));
    }
    b[6] = static_cast<unsigned char>((b[6] & 0x0F) | 0x40);   // version 4
    b[8] = static_cast<unsigned char>((b[8] & 0x3F) | 0x80);   // RFC 4122 variant
    char out[37];
    std::snprintf(out, sizeof out,
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
                  b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return out;
}

/// Whether two project folders are the same one, however spelled.
bool sameFolder(const std::string& a, const std::string& b)
{
    namespace fs = std::filesystem;
    std::error_code ea, eb;
    const fs::path pa = fs::weakly_canonical(a, ea);
    const fs::path pb = fs::weakly_canonical(b, eb);
    if (ea || eb) return a == b;
    return pa == pb;
}

}  // namespace

void Project::assignNewProjectId()
{
    m_projectId = newUuid();
}

Project::Project()
{
    // Timestamps left empty; no Qt dependency for time
    // The save code will populate them if needed
}

Project::~Project() = default;

// ---- Modification tracking ----

void Project::setModified(bool modified)
{
    m_modified_flag = modified;
}

// ---- Geometry ----

int Project::nextBodyId() const
{
    int next = 1;
    for (const BodyData& b : m_bodies) {
        if (b.id >= next) next = b.id + 1;
    }
    return next;
}

int Project::addBody(const TopoDS_Shape& shape, const std::string& name)
{
    // A project always contains at least one design.
    if (m_designs.empty()) {
        addDesign({});
    }

    BodyData body;
    body.id = nextBodyId();
    body.name = name.empty() ? format("Body%d", body.id) : name;
    body.designId = m_activeDesignId;
    body.shape = shape;
    m_bodies.push_back(body);
    setModified(true);
    return body.id;
}

void Project::addShape(const TopoDS_Shape& shape)
{
    addBody(shape);
}

void Project::setBodies(const std::vector<BodyData>& bodies)
{
    m_bodies = bodies;

    // Fill in anything the caller left unset, so a body can never reach the
    // save path without an id to name its file.
    for (BodyData& b : m_bodies) {
        if (b.id < 0) {
            b.id = nextBodyId();
        }
        if (b.name.empty()) {
            b.name = format("Body%d", b.id);
        }
        if (b.designId <= 0) {
            b.designId = m_activeDesignId;
        }
    }
    setModified(true);
}

void Project::clearShapes()
{
    m_bodies.clear();
    setModified(true);
}

// ---- Construction Planes ----

int Project::addConstructionPlane(const ConstructionPlaneData& plane)
{
    // A project always contains at least one design.
    if (m_designs.empty()) {
        addDesign({});
    }

    m_constructionPlanes.push_back(plane);
    ConstructionPlaneData& added = m_constructionPlanes.back();

    // A plane's id is its identity: sketches reference it by id
    // (SketchData::constructionPlaneId) and it names the file the plane is
    // saved to. Assign one here so a caller that does not track ids cannot
    // produce two planes claiming the same file.
    if (added.id <= 0) {
        added.id = nextConstructionPlaneId();
    }
    if (added.designId <= 0) {
        added.designId = m_activeDesignId;
    }
    setModified(true);
    return added.id;
}

void Project::setConstructionPlane(int index, const ConstructionPlaneData& plane)
{
    if (index >= 0 && index < static_cast<int>(m_constructionPlanes.size())) {
        m_constructionPlanes[index] = plane;
        setModified(true);
    }
}

void Project::setConstructionPlanes(
    const std::vector<ConstructionPlaneData>& planes)
{
    m_constructionPlanes = planes;
    setModified(true);
}

void Project::removeConstructionPlane(int index)
{
    if (index >= 0 && index < static_cast<int>(m_constructionPlanes.size())) {
        m_constructionPlanes.erase(m_constructionPlanes.begin() + index);
        setModified(true);
    }
}

void Project::clearConstructionPlanes()
{
    m_constructionPlanes.clear();
    setModified(true);
}

int Project::nextConstructionPlaneId() const
{
    int maxId = 0;
    for (const auto& plane : m_constructionPlanes) {
        if (plane.id > maxId) {
            maxId = plane.id;
        }
    }
    return maxId + 1;
}

bool Project::planeDependsOn(const std::vector<ConstructionPlaneData>& planes,
                             int planeId, int candidateRefId)
{
    if (candidateRefId < 0) return false;          // absolute / origin plane: no chain
    if (candidateRefId == planeId) return true;    // a plane relative to itself
    std::vector<int> visited;
    int cur = candidateRefId;
    while (cur >= 0) {
        if (cur == planeId) return true;
        if (std::find(visited.begin(), visited.end(), cur) != visited.end()) return false;  // pre-existing loop elsewhere; not ours
        visited.push_back(cur);
        const ConstructionPlaneData* q = nullptr;
        for (const auto& c : planes) if (c.id == cur) { q = &c; break; }
        if (!q) return false;
        // Follow both kinds of reference; check the second branch recursively.
        const int viaBase = (q->type == ConstructionPlaneType::OffsetFromPlane) ? q->basePlaneId : -1;
        const int viaCenter = q->centerRelative ? q->centerRefPlaneId : -1;
        if (viaBase >= 0 && viaCenter >= 0 && viaBase != viaCenter) {
            if (planeDependsOn(planes, planeId, viaCenter)) return true;
            cur = viaBase;
        } else {
            cur = viaBase >= 0 ? viaBase : viaCenter;
        }
    }
    return false;
}

const ConstructionPlaneData* Project::constructionPlaneById(int id) const
{
    for (const auto& plane : m_constructionPlanes) {
        if (plane.id == id) {
            return &plane;
        }
    }
    return nullptr;
}

// ---- Sketches ----

int Project::addDesign(const std::string& name)
{
    int id = 1;
    for (const DesignData& d : m_designs) {
        if (d.id >= id) id = d.id + 1;
    }

    DesignData design;
    design.id = id;
    design.name = name.empty() ? format("Design%d", id) : name;

    // The FIRST design keeps an empty prefix, so a project with one design
    // writes sketches/sketch_7.json rather than designs/1/sketches/... .
    // Only a second design introduces the designs/ level, and it does so
    // without disturbing the first. That keeps the common case flat and
    // readable on disk, which matters because the whole project is text
    // under version control.
    design.pathPrefix = m_designs.empty() ? std::string()
                                          : format("designs/%d/", id);
    m_designs.push_back(design);
    setModified(true);
    return id;
}

std::string Project::designPathPrefix(int designId) const
{
    for (const DesignData& d : m_designs) {
        if (d.id == designId) return d.pathPrefix;
    }
    return {};
}

int Project::nextFeatureId() const
{
    // Past every id the project holds now, and past every one it ever held:
    // deleting the newest sketch must not free its id for the next one,
    // since a reference from another project may still name it.
    int next = m_featureIdFloor;
    for (const SketchData& s : m_sketches) next = std::max(next, s.id + 1);
    for (const FeatureData& f : m_features) next = std::max(next, f.id + 1);
    return next;
}

void Project::retireFeatureIds()
{
    m_featureIdFloor = nextFeatureId();
}

PlaneBasis planeBasisFor(SketchPlane plane, double offset)
{
    const float o = static_cast<float>(offset);
    switch (plane) {
    case SketchPlane::XZ: return { {0, -o, 0}, {1,0,0}, {0,0,1}, {0,-1,0} };  // right-handed: n = u x v = X x Z = -Y
    case SketchPlane::YZ: return { {o, 0, 0}, {0,1,0}, {0,0,1}, {1,0,0} };
    case SketchPlane::XY:
    default:              return { {0, 0, o}, {1,0,0}, {0,1,0}, {0,0,1} };
    }
}

PlaneAxisLabels planeAxisLabels(SketchPlane plane)
{
    switch (plane) {
    case SketchPlane::XZ:     return { "X", "Z", "Y" };
    case SketchPlane::YZ:     return { "Y", "Z", "X" };
    case SketchPlane::Custom: return { "U", "V", "N" };
    case SketchPlane::XY:
    default:                  return { "X", "Y", "Z" };
    }
}

void Project::addSketch(const SketchData& sketch)
{
    // A project always contains at least one design; create it lazily so a
    // freshly constructed Project needs no special handling.
    if (m_designs.empty()) {
        const_cast<Project*>(this)->addDesign({});
    }

    m_sketches.push_back(sketch);
    if (m_sketches.back().designId <= 0) {
        m_sketches.back().designId = m_activeDesignId;
    }

    // A sketch's id is its identity: it names the file the sketch is saved
    // to. Assign one here so callers that do not track ids (the CLI, tests)
    // still produce a well-formed project rather than a directory of sketches
    // all claiming the same name.
    if (m_sketches.back().id < 0) {
        m_sketches.back().id = nextFeatureId();
    }
    retireFeatureIds();
    setModified(true);
}

void Project::setSketch(int index, const SketchData& sketch)
{
    if (index >= 0 && index < static_cast<int>(m_sketches.size())) {
        m_sketches[index] = sketch;
        retireFeatureIds();
        setModified(true);
    }
}

void Project::removeSketch(int index)
{
    if (index >= 0 && index < static_cast<int>(m_sketches.size())) {
        m_sketches.erase(m_sketches.begin() + index);
        setModified(true);
    }
}

void Project::setSketches(const std::vector<SketchData>& sketches)
{
    m_sketches = sketches;
    retireFeatureIds();
    setModified(true);
}

void Project::clearSketches()
{
    m_sketches.clear();
    setModified(true);
}

// ---- Parameters ----

void Project::setParameters(const std::vector<ParameterData>& params)
{
    m_parameters = params;
    setModified(true);
}

bool Project::addParameter(const ParameterData& param)
{
    if (m_designs.empty()) {
        addDesign({});
    }

    const int design = param.designId > 0 ? param.designId : m_activeDesignId;

    // A duplicate name is not a harmless collision: expressions resolve by
    // name, so the second one would shadow the first with no diagnostic.
    if (parameterByName(param.name, design) != nullptr) {
        return false;
    }

    m_parameters.push_back(param);
    m_parameters.back().designId = design;
    setModified(true);
    return true;
}

bool Project::addNamedPoint(const NamedPointData& np)
{
    if (m_designs.empty()) {
        addDesign({});
    }
    const int design = np.designId != 0 ? np.designId : m_activeDesignId;
    for (auto& existing : m_namedPoints) {
        if (existing.name == np.name && existing.designId == design) {
            existing.xExpr = np.xExpr;
            existing.yExpr = np.yExpr;
            existing.zExpr = np.zExpr;
            return true;
        }
    }
    NamedPointData added = np;
    added.designId = design;
    m_namedPoints.push_back(added);
    return true;
}

std::map<std::string, std::array<double, 3>> evaluateNamedPoints(
    const std::vector<NamedPointData>& points,
    const std::map<std::string, double>& params)
{
    std::map<std::string, std::array<double, 3>> out;
    out["origin"] = {0.0, 0.0, 0.0};   // built-in, always available
    for (const NamedPointData& np : points) {
        double x = 0, y = 0, z = 0;
        evaluateExpression(np.xExpr, x, params);
        evaluateExpression(np.yExpr, y, params);
        if (!np.zExpr.empty()) evaluateExpression(np.zExpr, z, params);
        out[np.name] = {x, y, z};
    }
    return out;
}

NamedPointProblem defineNamedPoint(const std::string& name,
                                   const std::string& coordText,
                                   const std::map<std::string, double>& params,
                                   NamedPointData& out,
                                   std::array<double, 3>* value)
{
    if (equalsIgnoreCase(name, "origin")) return NamedPointProblem::ReservedName;
    const std::vector<std::string> parts = sketch::splitCoordinate(coordText);
    if (parts.size() < 2 || parts.size() > 3) return NamedPointProblem::BadComponentCount;
    NamedPointData np;
    np.name = name;
    np.xExpr = parts[0];
    np.yExpr = parts[1];
    np.zExpr = parts.size() == 3 ? parts[2] : std::string("0");
    double vx = 0, vy = 0, vz = 0;
    if (!evaluateExpression(np.xExpr, vx, params)
        || !evaluateExpression(np.yExpr, vy, params)
        || !evaluateExpression(np.zExpr, vz, params)) {
        return NamedPointProblem::DoesNotEvaluate;
    }
    out = std::move(np);
    if (value) *value = {vx, vy, vz};
    return NamedPointProblem::None;
}

// ---- Named document objects -------------------------------------------

bool parseObjectKind(const std::string& word, ObjectKind& out)
{
    if (equalsIgnoreCase(word, "sketch")) { out = ObjectKind::Sketch; return true; }
    if (equalsIgnoreCase(word, "body"))   { out = ObjectKind::Body;   return true; }
    if (equalsIgnoreCase(word, "plane"))  { out = ObjectKind::Plane;  return true; }
    return false;
}

const char* objectKindName(ObjectKind kind)
{
    switch (kind) {
    case ObjectKind::Sketch: return "sketch";
    case ObjectKind::Body:   return "body";
    case ObjectKind::Plane:  return "plane";
    }
    return "object";
}

namespace {

/// (name, id) of every object of a kind, in list order.
std::vector<std::pair<std::string, int>> objectsOfKind(const Project& project, ObjectKind kind)
{
    std::vector<std::pair<std::string, int>> out;
    switch (kind) {
    case ObjectKind::Sketch:
        for (const auto& x : project.sketches()) out.emplace_back(x.name, x.id);
        break;
    case ObjectKind::Body:
        for (const auto& x : project.bodies()) out.emplace_back(x.name, x.id);
        break;
    case ObjectKind::Plane:
        for (const auto& x : project.constructionPlanes()) out.emplace_back(x.name, x.id);
        break;
    }
    return out;
}

bool wholeInt(const std::string& s, int& out)
{
    if (s.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (!end || *end != '\0') return false;
    out = static_cast<int>(v);
    return true;
}

}  // namespace

int objectCount(const Project& project, ObjectKind kind)
{
    return static_cast<int>(objectsOfKind(project, kind).size());
}

std::string objectNameAt(const Project& project, ObjectKind kind, int index)
{
    const auto objs = objectsOfKind(project, kind);
    if (index < 0 || index >= static_cast<int>(objs.size())) return {};
    return objs[static_cast<size_t>(index)].first;
}

int objectIdAt(const Project& project, ObjectKind kind, int index)
{
    const auto objs = objectsOfKind(project, kind);
    if (index < 0 || index >= static_cast<int>(objs.size())) return -1;
    return objs[static_cast<size_t>(index)].second;
}

bool objectNameTaken(const Project& project, ObjectKind kind, const std::string& name, int skipIndex)
{
    const auto objs = objectsOfKind(project, kind);
    for (size_t i = 0; i < objs.size(); ++i) {
        if (static_cast<int>(i) != skipIndex && objs[i].first == name) return true;
    }
    return false;
}

ObjectRef resolveObjectRef(const Project& project, ObjectKind kind, const std::string& token)
{
    ObjectRef ref;
    const auto objs = objectsOfKind(project, kind);
    if (objs.empty()) { ref.problem = ObjectRefProblem::NoneOfKind; return ref; }

    auto indexOfId = [&objs](int id) {
        for (size_t i = 0; i < objs.size(); ++i) if (objs[i].second == id) return static_cast<int>(i);
        return -1;
    };

    // Explicit "id=N": unambiguous by construction.
    if (token.size() >= 3 && equalsIgnoreCase(token.substr(0, 3), "id=")) {
        int wanted = 0;
        if (!wholeInt(token.substr(3), wanted)) { ref.problem = ObjectRefProblem::BadIdNumber; return ref; }
        ref.id = wanted;
        ref.index = indexOfId(wanted);
        if (ref.index < 0) ref.problem = ObjectRefProblem::NoSuchId;
        return ref;
    }

    int byName = -1;
    for (size_t i = 0; i < objs.size(); ++i) if (objs[i].first == token) { byName = static_cast<int>(i); break; }
    int asId = 0;
    const int byId = wholeInt(token, asId) ? indexOfId(asId) : -1;

    if (byName >= 0 && byId >= 0 && byName != byId) {
        ref.problem = ObjectRefProblem::Ambiguous;
        ref.id = asId;
        return ref;
    }
    if (byName >= 0) { ref.index = byName; ref.id = objs[static_cast<size_t>(byName)].second; return ref; }
    if (byId >= 0)   { ref.index = byId;   ref.id = asId; return ref; }
    ref.problem = ObjectRefProblem::NoSuchName;
    return ref;
}

// ---- Parameter bridge ---------------------------------------------------

namespace {

Parameter toEngineParameter(const ParameterData& pd)
{
    Parameter pp;
    pp.name = pd.name; pp.expression = pd.expression; pp.value = pd.value;
    pp.unit = pd.unit; pp.comment = pd.comment; pp.isUserParam = pd.isUserParam;
    pp.isReference = pd.isReference; pp.referenceSource = pd.referenceSource;
    return pp;
}

void fillFromEngine(ParameterData& pd, const Parameter& ep)
{
    pd.name = ep.name; pd.expression = ep.expression; pd.value = ep.value;
    pd.unit = ep.unit; pd.comment = ep.comment; pd.isUserParam = ep.isUserParam;
    pd.isReference = ep.isReference; pd.referenceSource = ep.referenceSource;
}

}  // namespace

ParameterEngine parameterEngineFrom(const std::vector<ParameterData>& params)
{
    ParameterEngine engine;
    std::vector<Parameter> cur;
    cur.reserve(params.size());
    for (const ParameterData& pd : params) cur.push_back(toEngineParameter(pd));
    engine.setParameters(cur);
    return engine;
}

std::vector<ParameterData> parametersFromEngine(const ParameterEngine& engine,
                                                const std::vector<ParameterData>& before,
                                                int designIdForNew)
{
    std::vector<ParameterData> after;
    after.reserve(before.size() + 1);
    for (const ParameterData& b : before) {
        const Parameter* ep = engine.parameter(b.name);
        if (!ep) continue;                 // the engine dropped it
        ParameterData pd = b;              // keeps designId and list order
        fillFromEngine(pd, *ep);
        after.push_back(pd);
    }
    for (const Parameter& ep : engine.parameters()) {
        bool known = false;
        for (const ParameterData& b : before) if (b.name == ep.name) { known = true; break; }
        if (known) continue;
        ParameterData pd;
        pd.designId = designIdForNew;
        fillFromEngine(pd, ep);
        after.push_back(pd);
    }
    return after;
}

const NamedPointData* Project::namedPointByName(const std::string& name, int design) const
{
    const int d = design != 0 ? design : m_activeDesignId;
    for (const auto& np : m_namedPoints)
        if (np.name == name && np.designId == d) return &np;
    return nullptr;
}

const ParameterData* Project::parameterByName(const std::string& name,
                                              int designId) const
{
    for (const ParameterData& p : m_parameters) {
        if (p.name == name && p.designId == designId) {
            return &p;
        }
    }
    return nullptr;
}

bool Project::renameParameter(const std::string& oldName,
                              const std::string& newName,
                              int designId)
{
    if (oldName == newName) {
        return true;
    }
    if (parameterByName(oldName, designId) == nullptr) {
        return false;
    }
    if (parameterByName(newName, designId) != nullptr) {
        return false;      // would shadow an existing parameter
    }

    for (ParameterData& p : m_parameters) {
        if (p.designId != designId) {
            continue;      // another design's "width" is not this one
        }
        if (p.name == oldName) {
            p.name = newName;
        }
        // Expressions in the SAME design may reference it, including the
        // renamed parameter's own expression.
        p.expression = renameIdentifierInExpression(p.expression, oldName, newName);
    }
    setModified(true);
    return true;
}

void Project::clearParameters()
{
    m_parameters.clear();
    setModified(true);
}

// ---- Features ----

void Project::addFeature(const FeatureData& feature)
{
    m_features.push_back(feature);
    retireFeatureIds();
    setModified(true);
}

void Project::setFeatures(const std::vector<FeatureData>& features)
{
    m_features = features;
    retireFeatureIds();
    setModified(true);
}

void Project::clearFeatures()
{
    m_features.clear();
    setModified(true);
}

// ---- Foreign Files ----

void Project::addForeignFile(const ForeignFileData& file)
{
    // Check if already exists
    for (const auto& existing : m_foreignFiles) {
        if (existing.path == file.path) {
            return;
        }
    }
    m_foreignFiles.push_back(file);
    setModified(true);
}

void Project::addForeignFile(const std::string& path, const std::string& category,
                              const std::string& description)
{
    ForeignFileData file;
    file.path = path;
    file.category = category;
    file.description = description;
    addForeignFile(file);
}

void Project::removeForeignFile(const std::string& path)
{
    for (size_t i = 0; i < m_foreignFiles.size(); ++i) {
        if (m_foreignFiles[i].path == path) {
            m_foreignFiles.erase(m_foreignFiles.begin() + static_cast<ptrdiff_t>(i));
            setModified(true);
            return;
        }
    }
}

void Project::setForeignFiles(const std::vector<ForeignFileData>& files)
{
    m_foreignFiles = files;
    setModified(true);
}

void Project::clearForeignFiles()
{
    m_foreignFiles.clear();
    setModified(true);
}

bool Project::isForeignFile(const std::string& relativePath) const
{
    for (const auto& file : m_foreignFiles) {
        if (file.path == relativePath) {
            return true;
        }
        // Check if path is under a foreign directory (e.g., "docs/" matches "docs/readme.txt")
        if (!file.path.empty() && file.path.back() == '/' &&
            relativePath.substr(0, file.path.size()) == file.path) {
            return true;
        }
    }
    return false;
}

const ForeignFileData* Project::foreignFileByPath(const std::string& path) const
{
    for (const auto& file : m_foreignFiles) {
        if (file.path == path) {
            return &file;
        }
    }
    return nullptr;
}

// ---- Create / Close ----

void Project::createNew(const std::string& name)
{
    close();
    m_name = name.empty() ? "Untitled" : name;
    m_modified_flag = false;
}

void Project::close()
{
    m_name.clear();
    m_author.clear();
    m_description.clear();
    m_units = "mm";
    m_projectPath.clear();
    m_modified_flag = false;
    m_projectId.clear();
    m_featureIdFloor = 1;

    m_bodies.clear();
    m_constructionPlanes.clear();
    m_sketches.clear();
    m_parameters.clear();
    m_features.clear();
    m_foreignFiles.clear();
    m_geometryFiles.clear();
    m_constructionPlaneFiles.clear();
    m_sketchFiles.clear();
}

std::string projectDirForSavePath(const std::string& path)
{
    namespace fs = std::filesystem;

    // A trailing separator names the directory itself.
    fs::path p(path);
    while (p.filename().empty() && p.has_parent_path() && p != p.root_path()) {
        p = p.parent_path();
    }

    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    if (ext != ".hcad") {
        return p.string();
    }

    std::error_code ec;
    if (fs::is_directory(p, ec)) {
        return p.string();                  // a legacy directory named *.hcad
    }
    if (fs::is_regular_file(p, ec)) {
        return p.parent_path().string();    // an existing manifest: its own project
    }
    // A new manifest name. Taking its parent as the project, as this once did,
    // wrote the project loose into whatever folder the name was typed in.
    const fs::path parent = p.parent_path();
    if (parent.filename() == p.stem()) {
        return parent.string();
    }
    return (parent / p.stem()).string();
}

namespace {

/// Path a sketch is saved to, derived from its feature id.
///
/// The id is the sketch's stable identity, so the filename survives deletion
/// of an earlier sketch. Format version 1 numbered these positionally, which
/// meant removing sketch 1 shifted every later sketch's contents into a
/// different file: unreadable diffs under version control, and wrong
/// per-file decoration in the feature tree.
std::string sketchRelPath(const hobbycad::SketchData& sketch, size_t index,
                          const std::string& designPrefix)
{
    // addSketch() assigns an id, but m_sketches can also be filled by
    // setSketch()/load(); fall back to the position rather than writing
    // every id-less sketch to the same file.
    const int id = sketch.id >= 0 ? sketch.id : static_cast<int>(index + 1);

    // The first design's prefix is empty, so a one-design project keeps a
    // flat sketches/ directory. A second design prefixes "designs/2/" and
    // leaves the first design's files untouched.
    return designPrefix + hobbycad::format("sketches/sketch_%d.json", id);
}

}  // namespace

// =====================================================================
//  File I/O — the same code with or without Qt
// =====================================================================
//  Directory layout, manifest lookup and BREP geometry files need no
//  Qt: keeping them out of the #if is what lets the library be built
//  without Qt and still open and save a project.

bool Project::save(const std::string& path, std::string* errorMsg)
{
    std::string savePath = path.empty() ? m_projectPath : path;
    if (savePath.empty()) {
        if (errorMsg) *errorMsg = "No save path specified";
        return false;
    }

    namespace fs = std::filesystem;

    // Project structure per project_definition.txt Section 5.2:
    //   my_widget/              <- directory (no .hcad extension)
    //     my_widget.hcad        <- manifest (named after directory)
    //     geometry/
    //     sketches/
    //     features/
    //     metadata/
    //
    // A directory, a new "name.hcad" or an existing manifest: one rule,
    // shared with the front ends' Save As.
    savePath = projectDirForSavePath(savePath);

    // Set project name from directory if not already set
    if (m_name.empty()) {
        fs::path dirPath(savePath);
        m_name = dirPath.filename().string();
    }

    // Create directory structure
    try {
        fs::create_directories(savePath);
        fs::create_directories(savePath + "/geometry");
        fs::create_directories(savePath + "/construction");
        fs::create_directories(savePath + "/sketches");

        // A design with a path prefix needs its own subtree. The first
        // design's prefix is empty, so this adds nothing for the common
        // single-design case.
        for (const DesignData& d : m_designs) {
            if (!d.pathPrefix.empty()) {
                fs::create_directories(savePath + "/" + d.pathPrefix + "sketches");
                fs::create_directories(savePath + "/" + d.pathPrefix + "geometry");
                fs::create_directories(savePath + "/" + d.pathPrefix + "construction");
            }
        }
        fs::create_directories(savePath + "/features");
        fs::create_directories(savePath + "/metadata");
    } catch (const fs::filesystem_error& e) {
        if (errorMsg) *errorMsg = std::string("Failed to create project directory: ") + e.what();
        return false;
    }

    // A project without an identity gets one the first time it is written;
    // every id it holds is retired before the manifest records the floor.
    if (m_projectId.empty()) assignNewProjectId();
    retireFeatureIds();

    // Save all components
    if (!saveGeometry(savePath, errorMsg)) return false;
    if (!saveConstructionPlanes(savePath, errorMsg)) return false;
    if (!saveSketches(savePath, errorMsg)) return false;
    if (!saveParameters(savePath, errorMsg)) return false;
    if (!saveFeatures(savePath, errorMsg)) return false;
    if (!saveManifest(savePath, errorMsg)) return false;

    m_projectPath = savePath;
    m_modified_flag = false;
    return true;
}

bool Project::saveGeometry(const std::string& dir, std::string* errorMsg)
{
    m_geometryFiles.clear();

    for (const BodyData& body : m_bodies) {
        // Named by id, like sketches, so deleting one body does not shift
        // every later body's contents into a different file.
        const std::string relPath =
            designPathPrefix(body.designId) + format("geometry/body_%d.brep", body.id);
        const std::string fullPath = dir + "/" + relPath;

        if (!brep_io::writeBrep(fullPath, {body.shape}, errorMsg)) {
            return false;
        }
        m_geometryFiles.push_back(relPath);
    }

    return true;
}

/// Find the .hcad manifest file in a project directory.
/// Returns empty string if not found.
static std::string findManifest(const std::string& dirPath)
{
    namespace fs = std::filesystem;

    fs::path dir(dirPath);

    // Look for <dirname>.hcad first (standard naming)
    std::string standardName = dir.filename().string() + ".hcad";
    std::string standardPath = dirPath + "/" + standardName;
    if (fs::exists(standardPath)) {
        return standardPath;
    }

    // Fall back to any .hcad file in the directory
    try {
        for (const auto& entry : fs::directory_iterator(dir)) {
            if (entry.is_regular_file()) {
                std::string ext = entry.path().extension().string();
                if (ext == ".hcad") {
                    return entry.path().string();
                }
            }
        }
    } catch (...) {
        // Directory iteration failed
    }

    return {};
}

bool Project::load(const std::string& path, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    std::string projectDir = path;
    std::string manifestPath;

    fs::path p(path);

    if (fs::is_regular_file(p)) {
        std::string ext = p.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".hcad") {
            // User specified the manifest file directly
            manifestPath = path;
            projectDir = p.parent_path().string();
        }
    } else if (fs::is_directory(p)) {
        // User specified the project directory
        projectDir = path;
        manifestPath = findManifest(projectDir);
    } else {
        if (errorMsg) *errorMsg = "Path does not exist: " + path;
        return false;
    }

    if (manifestPath.empty()) {
        if (errorMsg) *errorMsg = "Not a valid HobbyCAD project (no .hcad manifest found)";
        return false;
    }

    close();

    // Load manifest first
    if (!loadManifestFile(manifestPath, errorMsg)) return false;

    // Load all components
    if (!loadGeometry(projectDir, errorMsg)) return false;
    if (!loadConstructionPlanes(projectDir, errorMsg)) return false;
    if (!loadSketches(projectDir, errorMsg)) return false;
    if (!loadParameters(projectDir, errorMsg)) return false;
    if (!loadFeatures(projectDir, errorMsg)) return false;

    // A project saved before ids existed gets one now (written at its next
    // save), and a hand-edited floor can never sit below an id in use.
    if (m_projectId.empty()) assignNewProjectId();
    retireFeatureIds();

    m_projectPath = projectDir;
    m_modified_flag = false;
    return true;
}

bool Project::saveAs(const std::string& path, std::string* errorMsg)
{
    const std::string previousId = m_projectId;
    if (!path.empty() && !m_projectPath.empty()
        && !sameFolder(projectDirForSavePath(path), m_projectPath)) {
        assignNewProjectId();
    }
    if (save(path, errorMsg)) return true;
    m_projectId = previousId;
    return false;
}

void Project::forgetLocation()
{
    m_projectPath.clear();
    setModified(true);
}

bool Project::loadGeometry(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    m_bodies.clear();

    for (const std::string& relPath : m_geometryFiles) {
        std::string fullPath = dir + "/" + relPath;
        if (!fs::exists(fullPath)) {
            // Skip missing files (may have been deleted)
            continue;
        }

        auto shapes = brep_io::readBrep(fullPath, errorMsg);
        if (shapes.empty() && errorMsg && !errorMsg->empty()) {
            return false;
        }
        for (const TopoDS_Shape& shape : shapes) {
            BodyData body;
            // Recover the id from the filename it was saved under, so a
            // body keeps its identity across a round trip.
            body.id = -1;
            const auto us = relPath.rfind("body_");
            const auto dot = relPath.rfind(".brep");
            if (us != std::string::npos && dot != std::string::npos && dot > us) {
                try {
                    body.id = std::stoi(relPath.substr(us + 5, dot - us - 5));
                } catch (const std::exception&) {
                    body.id = -1;
                }
            }
            if (body.id < 0) {
                body.id = nextBodyId();
            }
            body.name = format("Body%d", body.id);
            body.designId = 1;
            for (const DesignData& d : m_designs) {
                if (!d.pathPrefix.empty()
                    && relPath.rfind(d.pathPrefix, 0) == 0) {
                    body.designId = d.id;
                    break;
                }
            }
            body.shape = shape;
            m_bodies.push_back(body);
        }
    }

    return true;
}

// =====================================================================
//  JSON Serialization — only available when compiled with Qt
// =====================================================================

#if HOBBYCAD_HAS_QT

// ---- JSON Serialization: Construction Planes ----

QJsonObject Project::constructionPlaneToJson(const ConstructionPlaneData& plane) const
{
    QJsonObject obj;
    obj["id"] = plane.id;
    obj["design_id"] = plane.designId;
    obj["name"] = QString::fromStdString(plane.name);
    obj["type"] = static_cast<int>(plane.type);
    obj["base_plane"] = static_cast<int>(plane.basePlane);
    obj["base_plane_id"] = plane.basePlaneId;

    // Origin point (plane center in absolute coordinates)
    obj["origin_x"] = plane.originX;
    obj["origin_y"] = plane.originY;
    obj["origin_z"] = plane.originZ;

    obj["offset"] = plane.offset;
    obj["primary_axis"] = static_cast<int>(plane.primaryAxis);
    obj["primary_angle"] = plane.primaryAngle;
    obj["secondary_axis"] = static_cast<int>(plane.secondaryAxis);
    obj["secondary_angle"] = plane.secondaryAngle;
    obj["roll_angle"] = plane.rollAngle;
    obj["center_relative"] = plane.centerRelative;
    obj["center_ref_plane"] = plane.centerRefPlaneId;
    obj["visible"] = plane.visible;
    return obj;
}

ConstructionPlaneData Project::constructionPlaneFromJson(const QJsonObject& json) const
{
    ConstructionPlaneData plane;
    plane.id = json["id"].toInt();
    // A missing value reads as design 1, the only sensible reading for a
    // hand-edited file: a plane belonging to no design would be orphaned.
    plane.designId = json["design_id"].toInt(1);
    plane.name = json["name"].toString().toStdString();
    plane.type = static_cast<ConstructionPlaneType>(json["type"].toInt());
    plane.basePlane = static_cast<SketchPlane>(json["base_plane"].toInt());
    plane.basePlaneId = json["base_plane_id"].toInt(-1);

    // Origin point (plane center in absolute coordinates)
    plane.originX = json["origin_x"].toDouble(0.0);
    plane.originY = json["origin_y"].toDouble(0.0);
    plane.originZ = json["origin_z"].toDouble(0.0);

    plane.offset = json["offset"].toDouble(0.0);
    plane.primaryAxis = static_cast<PlaneRotationAxis>(json["primary_axis"].toInt());
    plane.primaryAngle = json["primary_angle"].toDouble(0.0);
    plane.secondaryAxis = static_cast<PlaneRotationAxis>(json["secondary_axis"].toInt());
    plane.secondaryAngle = json["secondary_angle"].toDouble(0.0);
    plane.rollAngle = json["roll_angle"].toDouble(0.0);
    plane.centerRelative = json["center_relative"].toBool(false);
    plane.centerRefPlaneId = json["center_ref_plane"].toInt(-1);
    plane.visible = json["visible"].toBool(true);
    return plane;
}

// ---- JSON Serialization: Sketches ----

QJsonObject Project::sketchToJson(const SketchData& sketch) const
{
    QJsonObject obj;
    obj["feature_id"] = sketch.id;
    obj["design_id"] = sketch.designId;
    obj["name"] = QString::fromStdString(sketch.name);
    obj["plane"] = static_cast<int>(sketch.plane);
    obj["construction_plane_id"] = sketch.constructionPlaneId;
    obj["plane_offset"] = sketch.planeOffset;
    // Inline plane parameters (when not referencing a construction plane)
    if (sketch.constructionPlaneId < 0 && sketch.plane == SketchPlane::Custom) {
        obj["rotation_axis"] = static_cast<int>(sketch.rotationAxis);
        obj["rotation_angle"] = sketch.rotationAngle;
    }
    obj["grid_spacing"] = sketch.gridSpacing;
    if (sketch.flipView) obj["flip_view"] = true;  // heads/tails; omitted when default

    QJsonArray entities;
    for (const auto& entity : sketch.entities) {
        QJsonObject ent;
        ent["id"] = entity.id;
        ent["type"] = static_cast<int>(entity.type);

        QJsonArray pts;
        for (const auto& pt : entity.points) {
            QJsonArray ptArr;
            ptArr.append(pt.x);
            ptArr.append(pt.y);
            if (pt.z != 0.0) ptArr.append(pt.z);   // 2D stays [x,y]; 3D adds z
            pts.append(ptArr);
        }
        ent["points"] = pts;

        if (entity.type == SketchEntityType::Circle ||
            entity.type == SketchEntityType::Arc ||
            entity.type == SketchEntityType::Slot) {
            ent["radius"] = entity.radius;
        }
        if (entity.type == SketchEntityType::Arc) {
            ent["start_angle"] = entity.startAngle;
            ent["sweep_angle"] = entity.sweepAngle;
        }
        if (entity.type == SketchEntityType::Polygon) {
            ent["sides"] = entity.sides;
        }
        if (entity.type == SketchEntityType::Ellipse) {
            ent["major_radius"] = entity.majorRadius;
            ent["minor_radius"] = entity.minorRadius;
            ent["ellipse_rotation"] = entity.ellipseRotation;
            ent["ellipse_start"] = entity.ellipseStart;
            ent["ellipse_sweep"] = entity.ellipseSweep;
        }
        if (entity.type == SketchEntityType::Text) {
            ent["text"] = QString::fromStdString(entity.text);
            if (!entity.fontFamily.empty()) {
                ent["font_family"] = QString::fromStdString(entity.fontFamily);
            }
            ent["font_size"] = entity.fontSize;
            ent["font_bold"] = entity.fontBold;
            ent["font_italic"] = entity.fontItalic;
            if (!fuzzyIsNull(entity.textRotation)) {
                ent["text_rotation"] = entity.textRotation;
            }
        }
        if (entity.type == SketchEntityType::Slot && entity.arcFlipped) {
            ent["arc_flipped"] = true;
        }
        if (entity.type == SketchEntityType::Slot && !entity.pathEntityIds.empty()) {
            QJsonArray pids;
            for (int pid : entity.pathEntityIds) pids.append(pid);
            ent["path_entity_ids"] = pids;   // slot follows this centerline (unified single/multi)
        }
        if (entity.type == SketchEntityType::Spline && entity.splineBezier) {
            ent["spline_bezier"] = true;
        }
        if (entity.type == SketchEntityType::Spline && entity.splineClosed) {
            ent["spline_closed"] = true;
        }
        if (entity.type == SketchEntityType::Spline && entity.splineRational) {
            ent["spline_rational"] = true;
            QJsonArray wj;
            for (double w : entity.weights) wj.append(w);
            ent["weights"] = wj;
        }
        if (entity.type == SketchEntityType::Spline && entity.conicRho > 0.0) {
            ent["conic_rho"] = entity.conicRho;
        }
        ent["constrained"] = entity.constrained;
        ent["is_construction"] = entity.isConstruction;
        ent["is_centerline"] = entity.isCenterline;
        ent["color"] = entity.color;
        ent["offset_parent_id"] = entity.offsetParentId;
        ent["projection_source_id"] = entity.projectionSourceId;
        ent["projection_source_sketch_id"] = entity.projectionSourceSketchId;
        ent["offset_distance"] = entity.offsetDistance;
        ent["offset_side"] = entity.offsetSide;
        if (entity.groupId >= 0) {
            ent["group_id"] = entity.groupId;
        }
        if (entity.patternSourceId >= 0) {
            ent["pattern_source_id"] = entity.patternSourceId;
            ent["pattern_ix"] = entity.patternIx;
            ent["pattern_iy"] = entity.patternIy;
            if (entity.patternSuppressed) ent["pattern_suppressed"] = true;
        }
        // NOT inside the instance guard above: a flat master is the SOURCE
        // of a deformed pattern, so its patternSourceId is -1 by definition.
        // Written there, the flag would never be saved for the only kind of
        // entity that can carry it.
        if (entity.patternFlatMaster) ent["pattern_flat_master"] = true;

        entities.append(ent);
    }
    obj["entities"] = entities;

    // Serialize constraints
    QJsonArray constraints;
    for (const auto& constraint : sketch.constraints) {
        QJsonObject c;
        c["id"] = constraint.id;
        c["type"] = static_cast<int>(constraint.type);

        // Entity IDs
        QJsonArray eids;
        for (int eid : constraint.entityIds) {
            eids.append(eid);
        }
        c["entity_ids"] = eids;

        // Point indices
        QJsonArray pidxs;
        for (int pidx : constraint.pointIndices) {
            pidxs.append(pidx);
        }
        c["point_indices"] = pidxs;

        c["value"] = constraint.value;
        if (!constraint.expression.empty())
            c["expression"] = QString::fromStdString(constraint.expression);
        c["is_driving"] = constraint.isDriving;
        c["label_x"] = constraint.labelPosition.x;
        c["label_y"] = constraint.labelPosition.y;
        c["label_visible"] = constraint.labelVisible;
        c["enabled"] = constraint.enabled;
        // JSON cannot represent NaN; absence means "follow perimeter".
        if (!std::isnan(constraint.labelAngle)) {
            c["label_angle"] = constraint.labelAngle;
        }

        constraints.append(c);
    }
    obj["constraints"] = constraints;

    // Serialize groups.  Decomposed compounds (Rectangle, Polygon, ...)
    // exist only as primitives plus constraints bound by a named group,
    // so entityIds, constraintIds and each entity's group_id must all
    // round-trip or the compound loses its identity on reload.
    QJsonArray groups;
    for (const auto& g : sketch.groups) {
        QJsonObject go;
        go["id"] = g.id;
        go["name"] = QString::fromStdString(g.name);
        QJsonArray eids;
        for (int i : g.entityIds) eids.append(i);
        go["entity_ids"] = eids;
        QJsonArray cids;
        for (int i : g.constraintIds) cids.append(i);
        go["constraint_ids"] = cids;
        QJsonArray gids;
        for (int i : g.childGroupIds) gids.append(i);
        go["child_group_ids"] = gids;
        go["parent_group_id"] = g.parentGroupId;
        go["locked"] = g.locked;
        go["expanded"] = g.expanded;
        if (g.kind != sketch::GroupKind::User)
            go["kind"] = QString::fromLatin1(sketch::groupKindToken(g.kind));
        if (g.hasPivot) go["pivot"] = QJsonArray{g.pivot.x, g.pivot.y};
        if (g.hasPattern) {
            const sketch::RectPatternDef& pd = g.pattern;
            QJsonObject pat;
            pat["count_x"] = pd.countX;
            pat["count_y"] = pd.countY;
            pat["distance_x"] = pd.distanceX;
            pat["distance_y"] = pd.distanceY;
            pat["distance_type_x"] = static_cast<int>(pd.distanceTypeX);
            pat["distance_type_y"] = static_cast<int>(pd.distanceTypeY);
            pat["direction_x"] = static_cast<int>(pd.directionX);
            pat["direction_y"] = static_cast<int>(pd.directionY);
            pat["angle"] = pd.angle;
            pat["instance_angle"] = pd.instanceAngle;
            pat["link_spacing"] = pd.linkSpacing;
            pat["keep_spacing_on_resize"] = pd.keepSpacingOnResize;
            pat["margin_x"] = pd.marginX;
            pat["margin_y"] = pd.marginY;
            pat["spacing_ratio"] = pd.spacingRatio;
            if (pd.hasPivot) pat["pivot"] = QJsonArray{pd.pivot.x, pd.pivot.y};
            go["pattern"] = pat;
            go["pattern_kind"] = static_cast<int>(g.patternKind);
            if (g.patternGuideId >= 0) go["pattern_guide_id"] = g.patternGuideId;
            if (!g.patternSuppressed.empty()) {
                QJsonArray sup;
                for (const std::pair<int, int>& e : g.patternSuppressed)
                    sup.append(QJsonArray{e.first, e.second});
                go["pattern_suppressed"] = sup;
            }
            if (!g.patternFlips.empty()) {
                QJsonArray flips;
                for (const sketch::PatternInstanceFlip& f : g.patternFlips)
                    flips.append(QJsonArray{f.ix, f.iy, static_cast<int>(f.flip)});
                go["pattern_flips"] = flips;
            }
            if (g.patternKind == sketch::PatternKind::Circular) {
                const sketch::CircPatternDef& cd = g.circPattern;
                QJsonObject cp;
                cp["count"] = cd.count;
                cp["total_angle"] = cd.totalAngle;
                cp["start_angle"] = cd.startAngle;
                cp["radius"] = cd.radius;
                cp["fit"] = static_cast<int>(cd.fit);
                cp["direction"] = static_cast<int>(cd.direction);
                cp["orientation"] = static_cast<int>(cd.orientation);
                cp["instance_angle"] = cd.instanceAngle;
                cp["deform_method"] = QString::fromStdString(cd.deformation);
                // Only when pinned: unset, the center is derived from where the
                // source sits, so writing it would freeze a placement that is
                // meant to follow the source.
                if (cd.hasCenter) cp["center"] = QJsonArray{cd.center.x, cd.center.y};
                go["circ_pattern"] = cp;
            }
            if (g.patternKind == sketch::PatternKind::Path) {
                const sketch::PathPatternDef& pd = g.pathPattern;
                QJsonObject pp;
                QJsonArray ids;
                for (int id : pd.pathEntityIds) ids.append(id);
                pp["path_entity_ids"] = ids;
                pp["seed"] = QJsonArray{pd.seed.x, pd.seed.y};
                pp["spacing"] = pd.spacing;
                pp["direction"] = static_cast<int>(pd.direction);
                pp["orientation"] = static_cast<int>(pd.orientation);
                pp["instance_angle"] = pd.instanceAngle;
                pp["deform_method"] = QString::fromStdString(pd.deformation);
                pp["instances_are_real"] = pd.instancesAreReal;
                pp["tessellation"] = pd.tessellation;
                pp["tolerance"] = pd.tolerance;
                go["path_pattern"] = pp;
            }
            if (g.patternKind == sketch::PatternKind::Mirror) {
                const sketch::MirrorPatternDef& md = g.mirrorPattern;
                QJsonObject mp;
                mp["center"] = QJsonArray{md.center.x, md.center.y};
                mp["half_width"] = md.halfWidth;
                mp["half_height"] = md.halfHeight;
                mp["angle"] = md.angle;
                mp["neighbors"] = static_cast<int>(md.neighbors);
                QJsonArray lines;
                for (int one : md.lineIds) lines.append(one);
                mp["line_ids"] = lines;
                if (md.axisLineId >= 0) mp["axis_line_id"] = md.axisLineId;
                go["mirror_pattern"] = mp;
            }
            if (g.patternKind == sketch::PatternKind::RadialMirror) {
                const sketch::RadialMirrorPatternDef& rd = g.radialMirrorPattern;
                QJsonObject rp;
                rp["center"] = QJsonArray{rd.center.x, rd.center.y};
                rp["inner_radius"] = rd.innerRadius;
                rp["outer_radius"] = rd.outerRadius;
                rp["start_angle"] = rd.startAngle;
                rp["sweep"] = rd.sweep;
                rp["neighbors"] = static_cast<int>(rd.neighbors);
                rp["deform_method"] = QString::fromStdString(rd.deformation);
                QJsonArray edges;
                for (int one : rd.edgeIds) edges.append(one);
                rp["edge_ids"] = edges;
                if (rd.axisArcId >= 0) {
                    rp["axis_arc_id"] = rd.axisArcId;
                    rp["axis_edge"] = rd.axisEdge;
                }
                if (rd.centerPointId >= 0) rp["center_point_id"] = rd.centerPointId;
                go["radial_mirror_pattern"] = rp;
            }
        }
        groups.append(go);
    }
    obj["groups"] = groups;

    // Serialize background image (only if enabled)
    if (sketch.backgroundImage.enabled) {
        QJsonObject bg;
        bg["enabled"] = true;
        bg["storage"] = static_cast<int>(sketch.backgroundImage.storage);
        bg["file_path"] = QString::fromStdString(sketch.backgroundImage.filePath);
        bg["mime_type"] = QString::fromStdString(sketch.backgroundImage.mimeType);

        // Position and size
        bg["position_x"] = sketch.backgroundImage.position.x;
        bg["position_y"] = sketch.backgroundImage.position.y;
        bg["width"] = sketch.backgroundImage.width;
        bg["height"] = sketch.backgroundImage.height;
        bg["rotation"] = sketch.backgroundImage.rotation;

        // Display options
        bg["opacity"] = sketch.backgroundImage.opacity;
        bg["lock_aspect_ratio"] = sketch.backgroundImage.lockAspectRatio;
        bg["grayscale"] = sketch.backgroundImage.grayscale;
        bg["contrast"] = sketch.backgroundImage.contrast;
        bg["brightness"] = sketch.backgroundImage.brightness;

        // Calibration
        bg["calibrated"] = sketch.backgroundImage.calibrated;
        bg["calibration_scale"] = sketch.backgroundImage.calibrationScale;

        // Embed image data if storage is Embedded
        if (sketch.backgroundImage.storage == sketch::BackgroundStorage::Embedded &&
            !sketch.backgroundImage.imageData.empty()) {
            QByteArray rawData(reinterpret_cast<const char*>(sketch.backgroundImage.imageData.data()),
                               static_cast<int>(sketch.backgroundImage.imageData.size()));
            bg["image_data"] = QString::fromLatin1(rawData.toBase64());
        }

        obj["background_image"] = bg;
    }

    return obj;
}

SketchData Project::sketchFromJson(const QJsonObject& json) const
{
    SketchData sketch;
    // Absent in format version 1; assignSketchIds() fills those in on load.
    sketch.id = json["feature_id"].toInt(-1);
    // Absent means design 1: everything in a single-design project belongs
    // to it, so nothing written before designs existed is ambiguous.
    sketch.designId = json["design_id"].toInt(1);
    sketch.name = json["name"].toString().toStdString();
    sketch.plane = static_cast<SketchPlane>(json["plane"].toInt());
    sketch.constructionPlaneId = json["construction_plane_id"].toInt(-1);
    sketch.planeOffset = json["plane_offset"].toDouble(0.0);
    // Inline plane parameters (when not referencing a construction plane)
    if (sketch.constructionPlaneId < 0 && sketch.plane == SketchPlane::Custom) {
        sketch.rotationAxis = static_cast<PlaneRotationAxis>(
            json["rotation_axis"].toInt());
        sketch.rotationAngle = json["rotation_angle"].toDouble(0.0);
    }
    sketch.gridSpacing = json["grid_spacing"].toDouble(10.0);
    sketch.flipView = json["flip_view"].toBool(false);

    QJsonArray entities = json["entities"].toArray();
    for (const auto& entVal : entities) {
        QJsonObject ent = entVal.toObject();
        SketchEntityData entity;
        entity.id = ent["id"].toInt();
        entity.type = static_cast<SketchEntityType>(ent["type"].toInt());

        QJsonArray pts = ent["points"].toArray();
        for (const auto& ptVal : pts) {
            QJsonArray ptArr = ptVal.toArray();
            if (ptArr.size() >= 2) {
                const double z = ptArr.size() >= 3 ? ptArr[2].toDouble() : 0.0;
                entity.points.push_back(Point3(ptArr[0].toDouble(), ptArr[1].toDouble(), z));
            }
        }

        entity.radius = ent["radius"].toDouble();
        entity.startAngle = ent["start_angle"].toDouble();
        entity.sweepAngle = ent["sweep_angle"].toDouble();
        entity.sides = ent["sides"].toInt(6);  // Default 6 sides (hexagon)
        entity.majorRadius = ent["major_radius"].toDouble();
        entity.minorRadius = ent["minor_radius"].toDouble();
        entity.ellipseRotation = ent["ellipse_rotation"].toDouble();
        entity.ellipseStart = ent["ellipse_start"].toDouble();
        entity.ellipseSweep = ent.contains("ellipse_sweep") ? ent["ellipse_sweep"].toDouble() : 360.0;
        // Files written before the axes became geometry hold the center
        // only. Give them their axis points so an old sketch drags and
        // solves like a new one. The scalars are still what is saved, so
        // this does not change the file format.
        sketch::ensureEllipseAxisPoints(entity);
        entity.text = ent["text"].toString().toStdString();
        entity.fontFamily = ent["font_family"].toString().toStdString();
        entity.fontSize = ent["font_size"].toDouble(12.0);
        entity.fontBold = ent["font_bold"].toBool();
        entity.fontItalic = ent["font_italic"].toBool();
        entity.textRotation = ent["text_rotation"].toDouble();
        entity.arcFlipped = ent["arc_flipped"].toBool();
        if (ent.contains("path_entity_ids")) {
            entity.pathEntityIds.clear();
            for (const auto& v : ent["path_entity_ids"].toArray())
                entity.pathEntityIds.push_back(v.toInt());
        } else if (ent.contains("path_entity_id")) {
            const int pid = ent["path_entity_id"].toInt(-1);
            if (pid >= 0) entity.pathEntityIds = { pid };
        }
        entity.splineBezier = ent["spline_bezier"].toBool();
        entity.splineRational = ent["spline_rational"].toBool();
        entity.splineClosed = ent["spline_closed"].toBool();
        { const QJsonArray wj = ent["weights"].toArray(); entity.weights.clear();
          for (const auto& v : wj) entity.weights.push_back(v.toDouble()); }
        entity.conicRho = ent["conic_rho"].toDouble(0.0);
        entity.constrained = ent["constrained"].toBool();
        entity.isConstruction = ent["is_construction"].toBool();
        entity.isCenterline = ent["is_centerline"].toBool();
        entity.color = ent["color"].toInt(-1);
        entity.offsetParentId = ent["offset_parent_id"].toInt(-1);
        entity.projectionSourceId = ent["projection_source_id"].toInt(-1);
        entity.projectionSourceSketchId = ent["projection_source_sketch_id"].toInt(-1);
        entity.offsetDistance = ent["offset_distance"].toDouble();
        entity.offsetSide = ent["offset_side"].toInt();
        entity.groupId = ent["group_id"].toInt(-1);
        entity.patternSourceId = ent["pattern_source_id"].toInt(-1);
        entity.patternIx = ent["pattern_ix"].toInt(0);
        entity.patternIy = ent["pattern_iy"].toInt(0);
        entity.patternSuppressed = ent["pattern_suppressed"].toBool(false);
        entity.patternFlatMaster = ent["pattern_flat_master"].toBool(false);

        sketch.entities.push_back(entity);
    }

    // Deserialize constraints
    QJsonArray constraints = json["constraints"].toArray();
    for (const auto& cVal : constraints) {
        QJsonObject c = cVal.toObject();
        ConstraintData constraint;

        constraint.id = c["id"].toInt();
        constraint.type = static_cast<ConstraintType>(c["type"].toInt());

        // Entity IDs
        QJsonArray eids = c["entity_ids"].toArray();
        for (const auto& eid : eids) {
            constraint.entityIds.push_back(eid.toInt());
        }

        // Point indices
        QJsonArray pidxs = c["point_indices"].toArray();
        for (const auto& pidx : pidxs) {
            constraint.pointIndices.push_back(pidx.toInt());
        }

        constraint.value = c["value"].toDouble();
        constraint.expression = c["expression"].toString().toStdString();
        constraint.isDriving = c["is_driving"].toBool(true);
        constraint.labelPosition = Point2D(
            c["label_x"].toDouble(),
            c["label_y"].toDouble()
        );
        constraint.labelVisible = c["label_visible"].toBool(true);
        constraint.enabled = c["enabled"].toBool(true);
        if (c.contains("label_angle"))
            constraint.labelAngle = c["label_angle"].toDouble();

        sketch.constraints.push_back(constraint);
    }

    // Deserialize groups
    if (json.contains("groups")) {
        QJsonArray groups = json["groups"].toArray();
        for (const auto& gVal : groups) {
            QJsonObject go = gVal.toObject();
            sketch::Group g;
            g.id = go["id"].toInt();
            g.name = go["name"].toString().toStdString();
            for (const auto& v : go["entity_ids"].toArray())
                g.entityIds.push_back(v.toInt());
            for (const auto& v : go["constraint_ids"].toArray())
                g.constraintIds.push_back(v.toInt());
            for (const auto& v : go["child_group_ids"].toArray())
                g.childGroupIds.push_back(v.toInt());
            g.parentGroupId = go["parent_group_id"].toInt(-1);
            g.locked = go["locked"].toBool(false);
            g.expanded = go["expanded"].toBool(true);
            // Older files carry no kind; the name prefix says what they were.
            if (!go.contains("kind")
                || !sketch::parseGroupKindToken(go["kind"].toString().toStdString(), g.kind))
                g.kind = sketch::inferLegacyGroupKind(g.name);
            if (go.contains("pivot") && go["pivot"].isArray() && go["pivot"].toArray().size() == 2) {
                const QJsonArray pv = go["pivot"].toArray();
                g.hasPivot = true;
                g.pivot = {pv[0].toDouble(), pv[1].toDouble()};
            }
            if (go.contains("pattern") && go["pattern"].isObject()) {
                const QJsonObject pat = go["pattern"].toObject();
                sketch::RectPatternDef& pd = g.pattern;
                g.hasPattern = true;
                pd.countX = pat["count_x"].toInt(3);
                pd.countY = pat["count_y"].toInt(1);
                pd.distanceX = pat["distance_x"].toDouble(20.0);
                pd.distanceY = pat["distance_y"].toDouble(20.0);
                pd.distanceTypeX = static_cast<sketch::PatternDistance>(
                    pat["distance_type_x"].toInt(0));
                pd.distanceTypeY = static_cast<sketch::PatternDistance>(
                    pat["distance_type_y"].toInt(0));
                pd.directionX = static_cast<sketch::PatternDirection>(
                    pat["direction_x"].toInt(0));
                pd.directionY = static_cast<sketch::PatternDirection>(
                    pat["direction_y"].toInt(0));
                pd.angle = pat["angle"].toDouble();
                pd.instanceAngle = pat["instance_angle"].toDouble();
                pd.linkSpacing = pat["link_spacing"].toBool(false);
                // Older files predate the setting; they were made with the
                // spacing pinned, so that is what they load as.
                pd.keepSpacingOnResize = pat["keep_spacing_on_resize"].toBool(false);
                pd.marginX = pat["margin_x"].toDouble();
                pd.marginY = pat["margin_y"].toDouble();
                pd.spacingRatio = pat["spacing_ratio"].toDouble(1.0);
                if (pat.contains("pivot") && pat["pivot"].isArray()
                    && pat["pivot"].toArray().size() == 2) {
                    const QJsonArray pv = pat["pivot"].toArray();
                    pd.hasPivot = true;
                    pd.pivot = {pv[0].toDouble(), pv[1].toDouble()};
                }
                g.patternKind = static_cast<sketch::PatternKind>(go["pattern_kind"].toInt(0));
                g.patternGuideId = go["pattern_guide_id"].toInt(-1);
                if (go.contains("pattern_suppressed") && go["pattern_suppressed"].isArray()) {
                    for (const QJsonValue& v : go["pattern_suppressed"].toArray()) {
                        const QJsonArray pair = v.toArray();
                        if (pair.size() == 2)
                            g.patternSuppressed.push_back({pair[0].toInt(), pair[1].toInt()});
                    }
                }
                if (go.contains("pattern_flips") && go["pattern_flips"].isArray()) {
                    for (const QJsonValue& v : go["pattern_flips"].toArray()) {
                        const QJsonArray f = v.toArray();
                        if (f.size() == 3)
                            g.setInstanceFlip(f[0].toInt(), f[1].toInt(),
                                              static_cast<unsigned>(f[2].toInt()) & 3u);
                    }
                }
                if (go.contains("circ_pattern") && go["circ_pattern"].isObject()) {
                    const QJsonObject cp = go["circ_pattern"].toObject();
                    sketch::CircPatternDef& cd = g.circPattern;
                    cd.count = cp["count"].toInt(6);
                    cd.totalAngle = cp["total_angle"].toDouble(360.0);
                    cd.startAngle = cp["start_angle"].toDouble();
                    cd.radius = cp["radius"].toDouble(50.0);
                    cd.fit = static_cast<sketch::CircPatternFit>(cp["fit"].toInt(0));
                    cd.direction = static_cast<sketch::PatternDirection>(cp["direction"].toInt(0));
                    cd.orientation =
                        static_cast<sketch::PatternInstanceOrientation>(cp["orientation"].toInt(0));
                    cd.instanceAngle = cp["instance_angle"].toDouble();
                    cd.deformation = readDeformMethod(
                        cp.contains("deform_method"), cp["deform_method"].toString().toStdString(),
                        cp.contains("allow_deformation"), cp["allow_deformation"].toBool(false),
                        sketch::PatternKind::Circular, false);
                    if (cp.contains("center") && cp["center"].isArray()
                        && cp["center"].toArray().size() == 2) {
                        const QJsonArray cv = cp["center"].toArray();
                        cd.hasCenter = true;
                        cd.center = {cv[0].toDouble(), cv[1].toDouble()};
                    }
                }
                if (go.contains("path_pattern") && go["path_pattern"].isObject()) {
                    const QJsonObject pp = go["path_pattern"].toObject();
                    sketch::PathPatternDef& pd = g.pathPattern;
                    pd.pathEntityIds.clear();
                    for (const QJsonValue& v : pp["path_entity_ids"].toArray())
                        pd.pathEntityIds.push_back(v.toInt());
                    if (pp["seed"].isArray() && pp["seed"].toArray().size() == 2) {
                        const QJsonArray sv = pp["seed"].toArray();
                        pd.seed = {sv[0].toDouble(), sv[1].toDouble()};
                    }
                    pd.spacing = pp["spacing"].toDouble(20.0);
                    pd.direction = static_cast<sketch::PatternDirection>(
                        pp["direction"].toInt(static_cast<int>(sketch::PatternDirection::Symmetric)));
                    pd.orientation = static_cast<sketch::PatternInstanceOrientation>(
                        pp["orientation"].toInt(0));
                    pd.instanceAngle = pp["instance_angle"].toDouble();
                    pd.deformation = readDeformMethod(
                        pp.contains("deform_method"), pp["deform_method"].toString().toStdString(),
                        pp.contains("allow_deformation"), pp["allow_deformation"].toBool(false),
                        sketch::PatternKind::Path, false);
                    pd.instancesAreReal = pp["instances_are_real"].toBool(true);
                    pd.tessellation = pp["tessellation"].toDouble(0.05);
                    pd.tolerance = pp["tolerance"].toDouble(1e-6);
                }
                if (go.contains("mirror_pattern") && go["mirror_pattern"].isObject()) {
                    const QJsonObject mp = go["mirror_pattern"].toObject();
                    sketch::MirrorPatternDef& md = g.mirrorPattern;
                    if (mp["center"].isArray() && mp["center"].toArray().size() == 2) {
                        const QJsonArray cv = mp["center"].toArray();
                        md.center = {cv[0].toDouble(), cv[1].toDouble()};
                    }
                    md.halfWidth = mp["half_width"].toDouble(0.0);
                    md.halfHeight = mp["half_height"].toDouble(0.0);
                    md.angle = mp["angle"].toDouble(0.0);
                    md.neighbors = static_cast<unsigned>(
                        mp["neighbors"].toInt(static_cast<int>(sketch::MirrorE)));
                    if (mp["line_ids"].isArray()) {
                        const QJsonArray lv = mp["line_ids"].toArray();
                        for (int i = 0; i < 4 && i < lv.size(); ++i)
                            md.lineIds[i] = lv[i].toInt(-1);
                    }
                    md.axisLineId = mp["axis_line_id"].toInt(-1);
                }
                if (go.contains("radial_mirror_pattern")
                    && go["radial_mirror_pattern"].isObject()) {
                    const QJsonObject rp = go["radial_mirror_pattern"].toObject();
                    sketch::RadialMirrorPatternDef& rd = g.radialMirrorPattern;
                    if (rp["center"].isArray() && rp["center"].toArray().size() == 2) {
                        const QJsonArray cv = rp["center"].toArray();
                        rd.center = {cv[0].toDouble(), cv[1].toDouble()};
                    }
                    rd.innerRadius = rp["inner_radius"].toDouble(0.0);
                    rd.outerRadius = rp["outer_radius"].toDouble(0.0);
                    rd.startAngle = rp["start_angle"].toDouble(0.0);
                    rd.sweep = rp["sweep"].toDouble(0.0);
                    rd.neighbors = static_cast<unsigned>(
                        rp["neighbors"].toInt(static_cast<int>(
                            sketch::RadialMirrorPatternDef{}.neighbors)));
                    rd.deformation = readDeformMethod(
                        rp.contains("deform_method"), rp["deform_method"].toString().toStdString(),
                        rp.contains("allow_deformation"), rp["allow_deformation"].toBool(true),
                        sketch::PatternKind::RadialMirror, true);
                    if (rp["edge_ids"].isArray()) {
                        const QJsonArray ev = rp["edge_ids"].toArray();
                        for (int i = 0; i < 4 && i < ev.size(); ++i)
                            rd.edgeIds[i] = ev[i].toInt(-1);
                    }
                    rd.axisArcId = rp["axis_arc_id"].toInt(-1);
                    rd.axisEdge = rp["axis_edge"].toInt(sketch::MirrorEdgeRight);
                    rd.centerPointId = rp["center_point_id"].toInt(-1);
                }
            }
            sketch.groups.push_back(g);
        }
    }

    // Deserialize background image
    if (json.contains("background_image")) {
        QJsonObject bg = json["background_image"].toObject();

        sketch.backgroundImage.enabled = bg["enabled"].toBool(false);
        sketch.backgroundImage.storage = static_cast<sketch::BackgroundStorage>(
            bg["storage"].toInt(0));
        sketch.backgroundImage.filePath = bg["file_path"].toString().toStdString();
        sketch.backgroundImage.mimeType = bg["mime_type"].toString().toStdString();

        // Position and size
        sketch.backgroundImage.position = Point2D(
            bg["position_x"].toDouble(0),
            bg["position_y"].toDouble(0));
        sketch.backgroundImage.width = bg["width"].toDouble(100);
        sketch.backgroundImage.height = bg["height"].toDouble(100);
        sketch.backgroundImage.rotation = bg["rotation"].toDouble(0);

        // Display options
        sketch.backgroundImage.opacity = bg["opacity"].toDouble(0.5);
        sketch.backgroundImage.lockAspectRatio = bg["lock_aspect_ratio"].toBool(true);
        sketch.backgroundImage.grayscale = bg["grayscale"].toBool(false);
        sketch.backgroundImage.contrast = bg["contrast"].toDouble(1.0);
        sketch.backgroundImage.brightness = bg["brightness"].toDouble(0.0);

        // Calibration
        sketch.backgroundImage.calibrated = bg["calibrated"].toBool(false);
        sketch.backgroundImage.calibrationScale = bg["calibration_scale"].toDouble(1.0);

        // Embedded image data
        if (bg.contains("image_data")) {
            QByteArray decoded = QByteArray::fromBase64(
                bg["image_data"].toString().toLatin1());
            sketch.backgroundImage.imageData.assign(
                reinterpret_cast<const uint8_t*>(decoded.constData()),
                reinterpret_cast<const uint8_t*>(decoded.constData()) + decoded.size());
        }
    }

    return sketch;
}

// ---- JSON Serialization: Parameters ----

QJsonObject Project::parametersToJson() const
{
    QJsonObject obj;
    QJsonArray params;

    for (const auto& param : m_parameters) {
        QJsonObject p;
        p["design_id"] = param.designId;
        p["name"] = QString::fromStdString(param.name);
        p["expression"] = QString::fromStdString(param.expression);
        p["value"] = param.value;
        p["unit"] = QString::fromStdString(param.unit);
        p["comment"] = QString::fromStdString(param.comment);
        p["is_user_param"] = param.isUserParam;
        if (param.isReference) {
            p["is_reference"] = true;
            if (!param.referenceSource.empty())
                p["reference_source"] = QString::fromStdString(param.referenceSource);
        }
        params.append(p);
    }

    obj["parameters"] = params;
    return obj;
}

void Project::parametersFromJson(const QJsonObject& json)
{
    m_parameters.clear();
    QJsonArray params = json["parameters"].toArray();

    for (const auto& pVal : params) {
        QJsonObject p = pVal.toObject();
        ParameterData param;
        // A missing value reads as design 1, the only sensible reading for
        // a hand-edited file.
        param.designId = p["design_id"].toInt(1);
        param.name = p["name"].toString().toStdString();
        param.expression = p["expression"].toString().toStdString();
        param.value = p["value"].toDouble();
        param.unit = p["unit"].toString().toStdString();
        param.comment = p["comment"].toString().toStdString();
        param.isUserParam = p["is_user_param"].toBool(true);
        param.isReference = p["is_reference"].toBool(false);
        param.referenceSource = p["reference_source"].toString().toStdString();
        m_parameters.push_back(param);
    }
}

// ---- JSON Serialization: Features ----

static QString featureTypeToString(FeatureType type)
{
    switch (type) {
    case FeatureType::Origin:    return QStringLiteral("Origin");
    case FeatureType::Sketch:    return QStringLiteral("Sketch");
    case FeatureType::Extrude:   return QStringLiteral("Extrude");
    case FeatureType::Revolve:   return QStringLiteral("Revolve");
    case FeatureType::Fillet:    return QStringLiteral("Fillet");
    case FeatureType::Chamfer:   return QStringLiteral("Chamfer");
    case FeatureType::Hole:      return QStringLiteral("Hole");
    case FeatureType::Mirror:    return QStringLiteral("Mirror");
    case FeatureType::Pattern:   return QStringLiteral("Pattern");
    case FeatureType::Box:       return QStringLiteral("Box");
    case FeatureType::Cylinder:  return QStringLiteral("Cylinder");
    case FeatureType::Sphere:    return QStringLiteral("Sphere");
    case FeatureType::Move:      return QStringLiteral("Move");
    case FeatureType::Join:      return QStringLiteral("Join");
    case FeatureType::Cut:       return QStringLiteral("Cut");
    case FeatureType::Intersect: return QStringLiteral("Intersect");
    }
    return QStringLiteral("Unknown");
}

static FeatureType featureTypeFromString(const QString& str)
{
    if (str == QStringLiteral("Origin"))    return FeatureType::Origin;
    if (str == QStringLiteral("Sketch"))    return FeatureType::Sketch;
    if (str == QStringLiteral("Extrude"))   return FeatureType::Extrude;
    if (str == QStringLiteral("Revolve"))   return FeatureType::Revolve;
    if (str == QStringLiteral("Fillet"))    return FeatureType::Fillet;
    if (str == QStringLiteral("Chamfer"))   return FeatureType::Chamfer;
    if (str == QStringLiteral("Hole"))      return FeatureType::Hole;
    if (str == QStringLiteral("Mirror"))    return FeatureType::Mirror;
    if (str == QStringLiteral("Pattern"))   return FeatureType::Pattern;
    if (str == QStringLiteral("Box"))       return FeatureType::Box;
    if (str == QStringLiteral("Cylinder"))  return FeatureType::Cylinder;
    if (str == QStringLiteral("Sphere"))    return FeatureType::Sphere;
    if (str == QStringLiteral("Move"))      return FeatureType::Move;
    if (str == QStringLiteral("Join"))      return FeatureType::Join;
    if (str == QStringLiteral("Cut"))       return FeatureType::Cut;
    if (str == QStringLiteral("Intersect")) return FeatureType::Intersect;
    return FeatureType::Origin;
}

QJsonObject Project::featuresToJson() const
{
    QJsonObject obj;
    QJsonArray features;

    for (const auto& feature : m_features) {
        QJsonObject f;
        f["id"] = feature.id;
        f["type"] = featureTypeToString(feature.type);
        f["name"] = QString::fromStdString(feature.name);
        if (!feature.properties.isEmpty()) {
            f["properties"] = feature.properties;
        }
        features.append(f);
    }

    obj["features"] = features;
    return obj;
}

void Project::featuresFromJson(const QJsonObject& json)
{
    m_features.clear();
    QJsonArray features = json["features"].toArray();

    for (const auto& fVal : features) {
        QJsonObject f = fVal.toObject();
        FeatureData feature;
        feature.id = f["id"].toInt();
        feature.type = featureTypeFromString(f["type"].toString());
        feature.name = f["name"].toString().toStdString();
        feature.properties = f["properties"].toObject();
        m_features.push_back(feature);
    }
}

// ---- Manifest ----

QJsonObject Project::manifestToJson() const
{
    QJsonObject obj;

    // Version info
    obj["hobbycad_version"] = QString::fromLatin1(HOBBYCAD_VERSION);
    obj["format_version"] = FORMAT_VERSION;

    // Metadata
    obj["project_name"] = QString::fromStdString(m_name);
    obj["author"] = QString::fromStdString(m_author);
    obj["description"] = QString::fromStdString(m_description);
    obj["units"] = QString::fromStdString(m_units);
    obj["created"] = QString::fromStdString(m_created);
    obj["project_id"] = QString::fromStdString(m_projectId);
    obj["next_feature_id"] = nextFeatureId();
    obj["modified"] = QString::fromStdString(m_modified_time);

    // File references
    {
        QJsonArray geoArr;
        for (const auto& f : m_geometryFiles) {
            geoArr.append(QString::fromStdString(f));
        }
        obj["geometry"] = geoArr;
    }
    {
        QJsonArray cpArr;
        for (const auto& f : m_constructionPlaneFiles) {
            cpArr.append(QString::fromStdString(f));
        }
        obj["construction_planes"] = cpArr;
    }
    {
        QJsonArray npArr;
        for (const auto& np : m_namedPoints) {
            QJsonObject o;
            o["design_id"] = np.designId;
            o["name"] = QString::fromStdString(np.name);
            o["x"] = QString::fromStdString(np.xExpr);
            o["y"] = QString::fromStdString(np.yExpr);
            o["z"] = QString::fromStdString(np.zExpr);
            npArr.append(o);
        }
        obj["named_points"] = npArr;
    }
    {
        QJsonArray skArr;
        for (const auto& f : m_sketchFiles) {
            skArr.append(QString::fromStdString(f));
        }
        obj["sketches"] = skArr;
    }

    // Always written, even for the single design a project has today. That
    // is the whole point: a later reader never has to guess whether the
    // top-level sketches/ belongs to a design, so no conversion is needed.
    {
        QJsonArray designs;
        for (const DesignData& d : m_designs) {
            QJsonObject o;
            o["id"] = d.id;
            o["name"] = QString::fromStdString(d.name);
            o["path"] = QString::fromStdString(d.pathPrefix);
            designs.append(o);
        }
        obj["designs"] = designs;
        obj["active_design"] = m_activeDesignId;
    }
    obj["parameters"] = QStringLiteral("features/parameters.json");
    obj["features"] = QStringLiteral("features/feature_tree.json");

    // Foreign files (non-CAD content tracked by the project)
    if (!m_foreignFiles.empty()) {
        QJsonArray foreignArr;
        for (const auto& file : m_foreignFiles) {
            if (file.description.empty() && file.category.empty()) {
                // Simple string format for minimal entries
                foreignArr.append(QString::fromStdString(file.path));
            } else {
                // Object format with metadata
                QJsonObject fileObj;
                fileObj["path"] = QString::fromStdString(file.path);
                if (!file.description.empty()) {
                    fileObj["description"] = QString::fromStdString(file.description);
                }
                if (!file.category.empty()) {
                    fileObj["category"] = QString::fromStdString(file.category);
                }
                foreignArr.append(fileObj);
            }
        }
        obj["foreign_files"] = foreignArr;
    }

    return obj;
}

bool Project::manifestFromJson(const QJsonObject& json, std::string* errorMsg)
{
    // Check format version
    int formatVersion = json["format_version"].toInt(0);
    if (formatVersion > FORMAT_VERSION) {
        if (errorMsg) {
            *errorMsg = format(
                "Project was created with a newer version of HobbyCAD (format %d, this version supports %d)",
                formatVersion, FORMAT_VERSION);
        }
        return false;
    }

    // Metadata
    m_name = json["project_name"].toString().toStdString();
    m_author = json["author"].toString().toStdString();
    m_description = json["description"].toString().toStdString();
    m_units = json["units"].toString(QStringLiteral("mm")).toStdString();
    m_created = json["created"].toString().toStdString();
    m_projectId = json["project_id"].toString().toStdString();
    m_featureIdFloor = std::max(1, json["next_feature_id"].toInt(1));

    // Designs. An absent list is not an old format needing conversion; it
    // IS a project with one design, which is what every project written
    // before designs existed was. Synthesizing it here is the whole reason
    // no migration is needed.
    m_designs.clear();
    for (const auto& v : json["designs"].toArray()) {
        const QJsonObject o = v.toObject();
        DesignData d;
        d.id = o["id"].toInt(1);
        d.name = o["name"].toString().toStdString();
        d.pathPrefix = o["path"].toString().toStdString();
        m_designs.push_back(d);
    }
    if (m_designs.empty()) {
        DesignData only;
        only.id = 1;
        only.name = "Design1";
        only.pathPrefix.clear();     // files stay where they are
        m_designs.push_back(only);
    }
    m_activeDesignId = json["active_design"].toInt(m_designs.front().id);
    m_modified_time = json["modified"].toString().toStdString();

    // File references
    m_geometryFiles.clear();
    for (const auto& val : json["geometry"].toArray()) {
        m_geometryFiles.push_back(val.toString().toStdString());
    }

    m_constructionPlaneFiles.clear();
    for (const auto& val : json["construction_planes"].toArray()) {
        m_constructionPlaneFiles.push_back(val.toString().toStdString());
    }

    m_namedPoints.clear();
    for (const auto& val : json["named_points"].toArray()) {
        const QJsonObject o = val.toObject();
        NamedPointData np;
        np.designId = o["design_id"].toInt();
        np.name = o["name"].toString().toStdString();
        np.xExpr = o["x"].toString().toStdString();
        np.yExpr = o["y"].toString().toStdString();
        np.zExpr = o["z"].toString().toStdString();
        m_namedPoints.push_back(np);
    }

    m_sketchFiles.clear();
    for (const auto& val : json["sketches"].toArray()) {
        m_sketchFiles.push_back(val.toString().toStdString());
    }

    // Foreign files
    m_foreignFiles.clear();
    for (const auto& val : json["foreign_files"].toArray()) {
        ForeignFileData file;
        if (val.isString()) {
            // Simple string format
            file.path = val.toString().toStdString();
        } else if (val.isObject()) {
            // Object format with metadata
            QJsonObject fileObj = val.toObject();
            file.path = fileObj["path"].toString().toStdString();
            file.description = fileObj["description"].toString().toStdString();
            file.category = fileObj["category"].toString().toStdString();
        }
        if (!file.path.empty()) {
            m_foreignFiles.push_back(file);
        }
    }

    return true;
}

// ---- File I/O: Save ----

bool Project::saveManifest(const std::string& dir, std::string* errorMsg)
{
    // Manifest is named after the project: my_widget/my_widget.hcad
    namespace fs = std::filesystem;
    std::string dirName = fs::path(dir).filename().string();
    std::string manifestName = dirName + ".hcad";
    std::string path = dir + "/" + manifestName;

    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMsg) *errorMsg = "Failed to create manifest: " + file.errorString().toStdString();
        return false;
    }

    QJsonDocument doc(manifestToJson());
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

bool Project::saveConstructionPlanes(const std::string& dir, std::string* errorMsg)
{
    m_constructionPlaneFiles.clear();

    for (size_t i = 0; i < m_constructionPlanes.size(); ++i) {
        // Named by id, like sketches and bodies: deleting one plane must
        // not shift every later plane's contents into a different file,
        // and a sketch referencing plane 3 must keep finding plane 3.
        const ConstructionPlaneData& plane = m_constructionPlanes[i];
        std::string relPath = designPathPrefix(plane.designId)
                            + format("construction/plane_%d.json", plane.id);
        std::string fullPath = dir + "/" + relPath;

        QFile file(QString::fromStdString(fullPath));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (errorMsg) *errorMsg = "Failed to save construction plane: " + file.errorString().toStdString();
            return false;
        }

        QJsonDocument doc(constructionPlaneToJson(m_constructionPlanes[i]));
        file.write(doc.toJson(QJsonDocument::Indented));
        m_constructionPlaneFiles.push_back(relPath);
    }

    return true;
}

bool Project::saveSketches(const std::string& dir, std::string* errorMsg)
{
    m_sketchFiles.clear();

    for (size_t i = 0; i < m_sketches.size(); ++i) {
        std::string relPath = sketchRelPath(m_sketches[i], i,
                                           designPathPrefix(m_sketches[i].designId));
        std::string fullPath = dir + "/" + relPath;

        QFile file(QString::fromStdString(fullPath));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (errorMsg) *errorMsg = "Failed to save sketch: " + file.errorString().toStdString();
            return false;
        }

        QJsonDocument doc(sketchToJson(m_sketches[i]));
        file.write(doc.toJson(QJsonDocument::Indented));
        m_sketchFiles.push_back(relPath);
    }

    return true;
}

bool Project::saveParameters(const std::string& dir, std::string* errorMsg)
{
    std::string path = dir + "/features/parameters.json";
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMsg) *errorMsg = "Failed to save parameters: " + file.errorString().toStdString();
        return false;
    }

    QJsonDocument doc(parametersToJson());
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

bool Project::saveFeatures(const std::string& dir, std::string* errorMsg)
{
    std::string path = dir + "/features/feature_tree.json";
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMsg) *errorMsg = "Failed to save features: " + file.errorString().toStdString();
        return false;
    }

    QJsonDocument doc(featuresToJson());
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

// ---- File I/O: Load ----

bool Project::loadManifestFile(const std::string& manifestPath, std::string* errorMsg)
{
    QFile file(QString::fromStdString(manifestPath));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorMsg) *errorMsg = "Failed to read manifest: " + file.errorString().toStdString();
        return false;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (errorMsg) *errorMsg = "Invalid manifest JSON: " + parseError.errorString().toStdString();
        return false;
    }

    return manifestFromJson(doc.object(), errorMsg);
}

bool Project::loadConstructionPlanes(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    m_constructionPlanes.clear();

    for (const std::string& relPath : m_constructionPlaneFiles) {
        std::string fullPath = dir + "/" + relPath;
        if (!fs::exists(fullPath)) {
            continue;
        }

        QFile file(QString::fromStdString(fullPath));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (errorMsg) *errorMsg = "Failed to read construction plane: " + file.errorString().toStdString();
            return false;
        }

        QJsonParseError parseError;
        QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError) {
            if (errorMsg) *errorMsg = "Invalid construction plane JSON: " + parseError.errorString().toStdString();
            return false;
        }

        m_constructionPlanes.push_back(constructionPlaneFromJson(doc.object()));
    }

    return true;
}

bool Project::loadSketches(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    m_sketches.clear();

    for (const std::string& relPath : m_sketchFiles) {
        std::string fullPath = dir + "/" + relPath;
        if (!fs::exists(fullPath)) {
            continue;
        }

        QFile file(QString::fromStdString(fullPath));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (errorMsg) *errorMsg = "Failed to read sketch: " + file.errorString().toStdString();
            return false;
        }

        QJsonParseError parseError;
        QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError) {
            if (errorMsg) *errorMsg = "Invalid sketch JSON: " + parseError.errorString().toStdString();
            return false;
        }

        m_sketches.push_back(sketchFromJson(doc.object()));
    }

    return true;
}

bool Project::loadParameters(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    std::string path = dir + "/features/parameters.json";
    if (!fs::exists(path)) {
        // Parameters file is optional
        return true;
    }

    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorMsg) *errorMsg = "Failed to read parameters: " + file.errorString().toStdString();
        return false;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (errorMsg) *errorMsg = "Invalid parameters JSON: " + parseError.errorString().toStdString();
        return false;
    }

    parametersFromJson(doc.object());
    return true;
}

bool Project::loadFeatures(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    std::string path = dir + "/features/feature_tree.json";
    if (!fs::exists(path)) {
        // Features file is optional
        return true;
    }

    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorMsg) *errorMsg = "Failed to read features: " + file.errorString().toStdString();
        return false;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (errorMsg) *errorMsg = "Invalid features JSON: " + parseError.errorString().toStdString();
        return false;
    }

    featuresFromJson(doc.object());
    return true;
}

#else  // !HOBBYCAD_HAS_QT: nlohmann/json + std::fstream fallback

#include <nlohmann/json.hpp>
#include "hobbycad/base64.h"

// ---- File I/O helpers ----

static nlohmann::json readJsonFile(const std::string& path, std::string* errorMsg)
{
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        if (errorMsg) *errorMsg = "Failed to open: " + path;
        return {};
    }
    try {
        return nlohmann::json::parse(ifs);
    } catch (const nlohmann::json::parse_error& e) {
        if (errorMsg) *errorMsg = std::string("JSON parse error: ") + e.what();
        return {};
    }
}

static bool writeJsonFile(const std::string& path, const nlohmann::json& json,
                          std::string* errorMsg)
{
    std::ofstream ofs(path);
    if (!ofs.is_open()) {
        if (errorMsg) *errorMsg = "Failed to create: " + path;
        return false;
    }
    ofs << json.dump(4);
    if (!ofs.good()) {
        if (errorMsg) *errorMsg = "Failed to write: " + path;
        return false;
    }
    return true;
}

// ---- JSON Serialization: Construction Planes ----

nlohmann::json Project::constructionPlaneToJson(const ConstructionPlaneData& plane) const
{
    nlohmann::json obj;
    obj["id"] = plane.id;
    obj["design_id"] = plane.designId;
    obj["name"] = plane.name;
    obj["type"] = static_cast<int>(plane.type);
    obj["base_plane"] = static_cast<int>(plane.basePlane);
    obj["base_plane_id"] = plane.basePlaneId;

    // Origin point (plane center in absolute coordinates)
    obj["origin_x"] = plane.originX;
    obj["origin_y"] = plane.originY;
    obj["origin_z"] = plane.originZ;

    obj["offset"] = plane.offset;
    obj["primary_axis"] = static_cast<int>(plane.primaryAxis);
    obj["primary_angle"] = plane.primaryAngle;
    obj["secondary_axis"] = static_cast<int>(plane.secondaryAxis);
    obj["secondary_angle"] = plane.secondaryAngle;
    obj["roll_angle"] = plane.rollAngle;
    obj["center_relative"] = plane.centerRelative;
    obj["center_ref_plane"] = plane.centerRefPlaneId;
    obj["visible"] = plane.visible;
    return obj;
}

ConstructionPlaneData Project::constructionPlaneFromJson(const nlohmann::json& json) const
{
    ConstructionPlaneData plane;
    plane.id = json.value("id", 0);
    plane.designId = json.value("design_id", 1);
    plane.name = json.value("name", std::string{});
    plane.type = static_cast<ConstructionPlaneType>(json.value("type", 0));
    plane.basePlane = static_cast<SketchPlane>(json.value("base_plane", 0));
    plane.basePlaneId = json.value("base_plane_id", -1);

    // Origin point (plane center in absolute coordinates)
    plane.originX = json.value("origin_x", 0.0);
    plane.originY = json.value("origin_y", 0.0);
    plane.originZ = json.value("origin_z", 0.0);

    plane.offset = json.value("offset", 0.0);
    plane.primaryAxis = static_cast<PlaneRotationAxis>(json.value("primary_axis", 0));
    plane.primaryAngle = json.value("primary_angle", 0.0);
    plane.secondaryAxis = static_cast<PlaneRotationAxis>(json.value("secondary_axis", 0));
    plane.secondaryAngle = json.value("secondary_angle", 0.0);
    plane.rollAngle = json.value("roll_angle", 0.0);
    plane.centerRelative = json.value("center_relative", false);
    plane.centerRefPlaneId = json.value("center_ref_plane", -1);
    plane.visible = json.value("visible", true);
    return plane;
}

// ---- JSON Serialization: Sketches ----

nlohmann::json Project::sketchToJson(const SketchData& sketch) const
{
    nlohmann::json obj;
    obj["feature_id"] = sketch.id;
    obj["design_id"] = sketch.designId;
    obj["name"] = sketch.name;
    obj["plane"] = static_cast<int>(sketch.plane);
    obj["construction_plane_id"] = sketch.constructionPlaneId;
    obj["plane_offset"] = sketch.planeOffset;
    // Inline plane parameters (when not referencing a construction plane)
    if (sketch.constructionPlaneId < 0 && sketch.plane == SketchPlane::Custom) {
        obj["rotation_axis"] = static_cast<int>(sketch.rotationAxis);
        obj["rotation_angle"] = sketch.rotationAngle;
    }
    obj["grid_spacing"] = sketch.gridSpacing;
    if (sketch.flipView) obj["flip_view"] = true;  // heads/tails; omitted when default

    nlohmann::json entities = nlohmann::json::array();
    for (const auto& entity : sketch.entities) {
        nlohmann::json ent;
        ent["id"] = entity.id;
        ent["type"] = static_cast<int>(entity.type);

        nlohmann::json pts = nlohmann::json::array();
        for (const auto& pt : entity.points) {
            if (pt.z != 0.0) pts.push_back({pt.x, pt.y, pt.z});   // 2D stays [x,y]
            else             pts.push_back({pt.x, pt.y});
        }
        ent["points"] = pts;

        if (entity.type == SketchEntityType::Circle ||
            entity.type == SketchEntityType::Arc ||
            entity.type == SketchEntityType::Slot) {
            ent["radius"] = entity.radius;
        }
        if (entity.type == SketchEntityType::Arc) {
            ent["start_angle"] = entity.startAngle;
            ent["sweep_angle"] = entity.sweepAngle;
        }
        if (entity.type == SketchEntityType::Polygon) {
            ent["sides"] = entity.sides;
        }
        if (entity.type == SketchEntityType::Ellipse) {
            ent["major_radius"] = entity.majorRadius;
            ent["minor_radius"] = entity.minorRadius;
            ent["ellipse_rotation"] = entity.ellipseRotation;
            ent["ellipse_start"] = entity.ellipseStart;
            ent["ellipse_sweep"] = entity.ellipseSweep;
        }
        if (entity.type == SketchEntityType::Text) {
            ent["text"] = entity.text;
            if (!entity.fontFamily.empty()) {
                ent["font_family"] = entity.fontFamily;
            }
            ent["font_size"] = entity.fontSize;
            ent["font_bold"] = entity.fontBold;
            ent["font_italic"] = entity.fontItalic;
            if (!fuzzyIsNull(entity.textRotation)) {
                ent["text_rotation"] = entity.textRotation;
            }
        }
        if (entity.type == SketchEntityType::Slot && entity.arcFlipped) {
            ent["arc_flipped"] = true;
        }
        if (entity.type == SketchEntityType::Slot && !entity.pathEntityIds.empty())
            ent["path_entity_ids"] = entity.pathEntityIds;
        if (entity.type == SketchEntityType::Spline && entity.splineBezier) {
            ent["spline_bezier"] = true;
        }
        if (entity.type == SketchEntityType::Spline && entity.splineClosed) {
            ent["spline_closed"] = true;
        }
        if (entity.type == SketchEntityType::Spline && entity.splineRational) {
            ent["spline_rational"] = true;
            ent["weights"] = entity.weights;
        }
        if (entity.type == SketchEntityType::Spline && entity.conicRho > 0.0) {
            ent["conic_rho"] = entity.conicRho;
        }
        ent["constrained"] = entity.constrained;
        ent["is_construction"] = entity.isConstruction;
        ent["is_centerline"] = entity.isCenterline;
        ent["color"] = entity.color;
        ent["offset_parent_id"] = entity.offsetParentId;
        ent["projection_source_id"] = entity.projectionSourceId;
        ent["projection_source_sketch_id"] = entity.projectionSourceSketchId;
        ent["offset_distance"] = entity.offsetDistance;
        ent["offset_side"] = entity.offsetSide;
        if (entity.groupId >= 0) {
            ent["group_id"] = entity.groupId;
        }
        if (entity.patternSourceId >= 0) {
            ent["pattern_source_id"] = entity.patternSourceId;
            ent["pattern_ix"] = entity.patternIx;
            ent["pattern_iy"] = entity.patternIy;
            if (entity.patternSuppressed) ent["pattern_suppressed"] = true;
        }
        // NOT inside the instance guard above: a flat master is the SOURCE
        // of a deformed pattern, so its patternSourceId is -1 by definition.
        // Written there, the flag would never be saved for the only kind of
        // entity that can carry it.
        if (entity.patternFlatMaster) ent["pattern_flat_master"] = true;

        entities.push_back(ent);
    }
    obj["entities"] = entities;

    // Serialize constraints
    nlohmann::json constraints = nlohmann::json::array();
    for (const auto& constraint : sketch.constraints) {
        nlohmann::json c;
        c["id"] = constraint.id;
        c["type"] = static_cast<int>(constraint.type);

        // Entity IDs
        nlohmann::json eids = nlohmann::json::array();
        for (int eid : constraint.entityIds) {
            eids.push_back(eid);
        }
        c["entity_ids"] = eids;

        // Point indices
        nlohmann::json pidxs = nlohmann::json::array();
        for (int pidx : constraint.pointIndices) {
            pidxs.push_back(pidx);
        }
        c["point_indices"] = pidxs;

        c["value"] = constraint.value;
        if (!constraint.expression.empty())
            c["expression"] = constraint.expression;
        c["is_driving"] = constraint.isDriving;
        c["label_x"] = constraint.labelPosition.x;
        c["label_y"] = constraint.labelPosition.y;
        c["label_visible"] = constraint.labelVisible;
        c["enabled"] = constraint.enabled;
        // JSON cannot represent NaN; absence means "follow perimeter".
        if (!std::isnan(constraint.labelAngle)) {
            c["label_angle"] = constraint.labelAngle;
        }

        constraints.push_back(c);
    }
    obj["constraints"] = constraints;

    // Serialize groups.  Decomposed compounds (Rectangle, Polygon, ...)
    // exist only as primitives plus constraints bound by a named group,
    // so entityIds, constraintIds and each entity's group_id must all
    // round-trip or the compound loses its identity on reload.
    nlohmann::json groups = nlohmann::json::array();
    for (const auto& g : sketch.groups) {
        nlohmann::json go;
        go["id"] = g.id;
        go["name"] = g.name;
        go["entity_ids"] = g.entityIds;
        go["constraint_ids"] = g.constraintIds;
        go["child_group_ids"] = g.childGroupIds;
        go["parent_group_id"] = g.parentGroupId;
        go["locked"] = g.locked;
        go["expanded"] = g.expanded;
        if (g.kind != sketch::GroupKind::User) go["kind"] = sketch::groupKindToken(g.kind);
        if (g.hasPivot) go["pivot"] = std::vector<double>{g.pivot.x, g.pivot.y};
        if (g.hasPattern) {
            const sketch::RectPatternDef& pd = g.pattern;
            nlohmann::json pat;
            pat["count_x"] = pd.countX;
            pat["count_y"] = pd.countY;
            pat["distance_x"] = pd.distanceX;
            pat["distance_y"] = pd.distanceY;
            pat["distance_type_x"] = static_cast<int>(pd.distanceTypeX);
            pat["distance_type_y"] = static_cast<int>(pd.distanceTypeY);
            pat["direction_x"] = static_cast<int>(pd.directionX);
            pat["direction_y"] = static_cast<int>(pd.directionY);
            pat["angle"] = pd.angle;
            pat["instance_angle"] = pd.instanceAngle;
            pat["link_spacing"] = pd.linkSpacing;
            pat["keep_spacing_on_resize"] = pd.keepSpacingOnResize;
            pat["margin_x"] = pd.marginX;
            pat["margin_y"] = pd.marginY;
            pat["spacing_ratio"] = pd.spacingRatio;
            if (pd.hasPivot) pat["pivot"] = std::vector<double>{pd.pivot.x, pd.pivot.y};
            go["pattern"] = pat;
            go["pattern_kind"] = static_cast<int>(g.patternKind);
            if (g.patternGuideId >= 0) go["pattern_guide_id"] = g.patternGuideId;
            if (!g.patternSuppressed.empty()) {
                nlohmann::json sup = nlohmann::json::array();
                for (const std::pair<int, int>& e : g.patternSuppressed)
                    sup.push_back(std::vector<int>{e.first, e.second});
                go["pattern_suppressed"] = sup;
            }
            if (!g.patternFlips.empty()) {
                nlohmann::json flips = nlohmann::json::array();
                for (const sketch::PatternInstanceFlip& f : g.patternFlips)
                    flips.push_back(std::vector<int>{f.ix, f.iy, static_cast<int>(f.flip)});
                go["pattern_flips"] = flips;
            }
            if (g.patternKind == sketch::PatternKind::Circular) {
                const sketch::CircPatternDef& cd = g.circPattern;
                nlohmann::json cp;
                cp["count"] = cd.count;
                cp["total_angle"] = cd.totalAngle;
                cp["start_angle"] = cd.startAngle;
                cp["radius"] = cd.radius;
                cp["fit"] = static_cast<int>(cd.fit);
                cp["direction"] = static_cast<int>(cd.direction);
                cp["orientation"] = static_cast<int>(cd.orientation);
                cp["instance_angle"] = cd.instanceAngle;
                cp["deform_method"] = cd.deformation;
                if (cd.hasCenter) cp["center"] = std::vector<double>{cd.center.x, cd.center.y};
                go["circ_pattern"] = cp;
            }
            if (g.patternKind == sketch::PatternKind::Path) {
                const sketch::PathPatternDef& pd = g.pathPattern;
                nlohmann::json pp = nlohmann::json::object();
                pp["path_entity_ids"] = pd.pathEntityIds;
                pp["seed"] = std::vector<double>{pd.seed.x, pd.seed.y};
                pp["spacing"] = pd.spacing;
                pp["direction"] = static_cast<int>(pd.direction);
                pp["orientation"] = static_cast<int>(pd.orientation);
                pp["instance_angle"] = pd.instanceAngle;
                pp["deform_method"] = pd.deformation;
                pp["instances_are_real"] = pd.instancesAreReal;
                pp["tessellation"] = pd.tessellation;
                pp["tolerance"] = pd.tolerance;
                go["path_pattern"] = pp;
            }
            if (g.patternKind == sketch::PatternKind::Mirror) {
                const sketch::MirrorPatternDef& md = g.mirrorPattern;
                nlohmann::json mp = nlohmann::json::object();
                mp["center"] = std::vector<double>{md.center.x, md.center.y};
                mp["half_width"] = md.halfWidth;
                mp["half_height"] = md.halfHeight;
                mp["angle"] = md.angle;
                mp["neighbors"] = static_cast<int>(md.neighbors);
                mp["line_ids"] = std::vector<int>(md.lineIds, md.lineIds + 4);
                if (md.axisLineId >= 0) mp["axis_line_id"] = md.axisLineId;
                go["mirror_pattern"] = mp;
            }
            if (g.patternKind == sketch::PatternKind::RadialMirror) {
                const sketch::RadialMirrorPatternDef& rd = g.radialMirrorPattern;
                nlohmann::json rp = nlohmann::json::object();
                rp["center"] = std::vector<double>{rd.center.x, rd.center.y};
                rp["inner_radius"] = rd.innerRadius;
                rp["outer_radius"] = rd.outerRadius;
                rp["start_angle"] = rd.startAngle;
                rp["sweep"] = rd.sweep;
                rp["neighbors"] = static_cast<int>(rd.neighbors);
                rp["deform_method"] = rd.deformation;
                rp["edge_ids"] = std::vector<int>(rd.edgeIds, rd.edgeIds + 4);
                if (rd.axisArcId >= 0) {
                    rp["axis_arc_id"] = rd.axisArcId;
                    rp["axis_edge"] = rd.axisEdge;
                }
                if (rd.centerPointId >= 0) rp["center_point_id"] = rd.centerPointId;
                go["radial_mirror_pattern"] = rp;
            }
        }
        groups.push_back(go);
    }
    obj["groups"] = groups;

    // Serialize background image (only if enabled)
    if (sketch.backgroundImage.enabled) {
        nlohmann::json bg;
        bg["enabled"] = true;
        bg["storage"] = static_cast<int>(sketch.backgroundImage.storage);
        bg["file_path"] = sketch.backgroundImage.filePath;
        bg["mime_type"] = sketch.backgroundImage.mimeType;

        // Position and size
        bg["position_x"] = sketch.backgroundImage.position.x;
        bg["position_y"] = sketch.backgroundImage.position.y;
        bg["width"] = sketch.backgroundImage.width;
        bg["height"] = sketch.backgroundImage.height;
        bg["rotation"] = sketch.backgroundImage.rotation;

        // Display options
        bg["opacity"] = sketch.backgroundImage.opacity;
        bg["lock_aspect_ratio"] = sketch.backgroundImage.lockAspectRatio;
        bg["grayscale"] = sketch.backgroundImage.grayscale;
        bg["contrast"] = sketch.backgroundImage.contrast;
        bg["brightness"] = sketch.backgroundImage.brightness;

        // Calibration
        bg["calibrated"] = sketch.backgroundImage.calibrated;
        bg["calibration_scale"] = sketch.backgroundImage.calibrationScale;

        // Embed image data if storage is Embedded
        if (sketch.backgroundImage.storage == sketch::BackgroundStorage::Embedded &&
            !sketch.backgroundImage.imageData.empty()) {
            bg["image_data"] = hobbycad::base64Encode(sketch.backgroundImage.imageData);
        }

        obj["background_image"] = bg;
    }

    return obj;
}

SketchData Project::sketchFromJson(const nlohmann::json& json) const
{
    SketchData sketch;
    // Absent in format version 1; assignSketchIds() fills those in on load.
    sketch.id = json.value("feature_id", -1);
    sketch.designId = json.value("design_id", 1);
    sketch.name = json.value("name", std::string{});
    sketch.plane = static_cast<SketchPlane>(json.value("plane", 0));
    sketch.constructionPlaneId = json.value("construction_plane_id", -1);
    sketch.planeOffset = json.value("plane_offset", 0.0);
    // Inline plane parameters (when not referencing a construction plane)
    if (sketch.constructionPlaneId < 0 && sketch.plane == SketchPlane::Custom) {
        sketch.rotationAxis = static_cast<PlaneRotationAxis>(
            json.value("rotation_axis", 0));
        sketch.rotationAngle = json.value("rotation_angle", 0.0);
    }
    sketch.gridSpacing = json.value("grid_spacing", 10.0);
    sketch.flipView = json.value("flip_view", false);

    if (json.contains("entities")) {
        for (const auto& ent : json["entities"]) {
            SketchEntityData entity;
            entity.id = ent.value("id", 0);
            entity.type = static_cast<SketchEntityType>(ent.value("type", 0));

            if (ent.contains("points")) {
                for (const auto& ptArr : ent["points"]) {
                    if (ptArr.is_array() && ptArr.size() >= 2) {
                        const double z = ptArr.size() >= 3 ? ptArr[2].get<double>() : 0.0;
                        entity.points.push_back(Point3(
                            ptArr[0].get<double>(), ptArr[1].get<double>(), z));
                    }
                }
            }

            entity.radius = ent.value("radius", 0.0);
            entity.startAngle = ent.value("start_angle", 0.0);
            entity.sweepAngle = ent.value("sweep_angle", 0.0);
            entity.sides = ent.value("sides", 6);
            entity.majorRadius = ent.value("major_radius", 0.0);
            entity.minorRadius = ent.value("minor_radius", 0.0);
            entity.ellipseRotation = ent.value("ellipse_rotation", 0.0);
            entity.ellipseStart = ent.value("ellipse_start", 0.0);
            entity.ellipseSweep = ent.value("ellipse_sweep", 360.0);
            // Same migration as the Qt half above: an older file carries the
            // center only, and the axis points are derived from the scalars.
            sketch::ensureEllipseAxisPoints(entity);
            entity.text = ent.value("text", std::string{});
            entity.fontFamily = ent.value("font_family", std::string{});
            entity.fontSize = ent.value("font_size", 12.0);
            entity.fontBold = ent.value("font_bold", false);
            entity.fontItalic = ent.value("font_italic", false);
            entity.textRotation = ent.value("text_rotation", 0.0);
            entity.arcFlipped = ent.value("arc_flipped", false);
            if (ent.contains("path_entity_ids"))
                entity.pathEntityIds = ent["path_entity_ids"].get<std::vector<int>>();
            else if (ent.contains("path_entity_id")) {
                const int pid = ent.value("path_entity_id", -1);
                if (pid >= 0) entity.pathEntityIds = { pid };
            }
            entity.splineBezier = ent.value("spline_bezier", false);
            entity.splineRational = ent.value("spline_rational", false);
            entity.splineClosed = ent.value("spline_closed", false);
            if (ent.contains("weights")) entity.weights = ent["weights"].get<std::vector<double>>();
            entity.conicRho = ent.value("conic_rho", 0.0);
            entity.constrained = ent.value("constrained", false);
            entity.isConstruction = ent.value("is_construction", false);
            entity.isCenterline = ent.value("is_centerline", false);
            entity.color = ent.value("color", -1);
            entity.offsetParentId = ent.value("offset_parent_id", -1);
            entity.projectionSourceId = ent.value("projection_source_id", -1);
            entity.projectionSourceSketchId = ent.value("projection_source_sketch_id", -1);
            entity.offsetDistance = ent.value("offset_distance", 0.0);
            entity.offsetSide = ent.value("offset_side", 0);
            entity.groupId = ent.value("group_id", -1);
            entity.patternSourceId = ent.value("pattern_source_id", -1);
            entity.patternIx = ent.value("pattern_ix", 0);
            entity.patternIy = ent.value("pattern_iy", 0);
            entity.patternSuppressed = ent.value("pattern_suppressed", false);
            entity.patternFlatMaster = ent.value("pattern_flat_master", false);

            sketch.entities.push_back(entity);
        }
    }

    // Deserialize constraints
    if (json.contains("constraints")) {
        for (const auto& c : json["constraints"]) {
            ConstraintData constraint;

            constraint.id = c.value("id", 0);
            constraint.type = static_cast<ConstraintType>(c.value("type", 0));

            // Entity IDs
            if (c.contains("entity_ids")) {
                for (const auto& eid : c["entity_ids"]) {
                    constraint.entityIds.push_back(eid.get<int>());
                }
            }

            // Point indices
            if (c.contains("point_indices")) {
                for (const auto& pidx : c["point_indices"]) {
                    constraint.pointIndices.push_back(pidx.get<int>());
                }
            }

            constraint.value = c.value("value", 0.0);
            constraint.expression = c.value("expression", std::string());
            constraint.isDriving = c.value("is_driving", true);
            constraint.labelPosition = Point2D(
                c.value("label_x", 0.0),
                c.value("label_y", 0.0)
            );
            constraint.labelVisible = c.value("label_visible", true);
            constraint.enabled = c.value("enabled", true);
            if (c.contains("label_angle"))
                constraint.labelAngle = c["label_angle"].get<double>();

            sketch.constraints.push_back(constraint);
        }
    }

    // Deserialize groups
    if (json.contains("groups")) {
        for (const auto& go : json["groups"]) {
            sketch::Group g;
            g.id = go.value("id", 0);
            g.name = go.value("name", std::string{});
            if (go.contains("entity_ids"))
                g.entityIds = go["entity_ids"].get<std::vector<int>>();
            if (go.contains("constraint_ids"))
                g.constraintIds = go["constraint_ids"].get<std::vector<int>>();
            if (go.contains("child_group_ids"))
                g.childGroupIds = go["child_group_ids"].get<std::vector<int>>();
            g.parentGroupId = go.value("parent_group_id", -1);
            g.locked = go.value("locked", false);
            g.expanded = go.value("expanded", true);
            // Older files carry no kind; the name prefix says what they were.
            if (!go.contains("kind")
                || !sketch::parseGroupKindToken(go.value("kind", std::string{}), g.kind))
                g.kind = sketch::inferLegacyGroupKind(g.name);
            if (go.contains("pivot") && go["pivot"].is_array() && go["pivot"].size() == 2) {
                g.hasPivot = true;
                g.pivot = {go["pivot"][0].get<double>(), go["pivot"][1].get<double>()};
            }
            if (go.contains("pattern") && go["pattern"].is_object()) {
                const nlohmann::json& pat = go["pattern"];
                sketch::RectPatternDef& pd = g.pattern;
                g.hasPattern = true;
                pd.countX = pat.value("count_x", 3);
                pd.countY = pat.value("count_y", 1);
                pd.distanceX = pat.value("distance_x", 20.0);
                pd.distanceY = pat.value("distance_y", 20.0);
                pd.distanceTypeX = static_cast<sketch::PatternDistance>(
                    pat.value("distance_type_x", 0));
                pd.distanceTypeY = static_cast<sketch::PatternDistance>(
                    pat.value("distance_type_y", 0));
                pd.directionX = static_cast<sketch::PatternDirection>(
                    pat.value("direction_x", 0));
                pd.directionY = static_cast<sketch::PatternDirection>(
                    pat.value("direction_y", 0));
                pd.angle = pat.value("angle", 0.0);
                pd.instanceAngle = pat.value("instance_angle", 0.0);
                pd.linkSpacing = pat.value("link_spacing", false);
                pd.keepSpacingOnResize = pat.value("keep_spacing_on_resize", false);
                pd.marginX = pat.value("margin_x", 0.0);
                pd.marginY = pat.value("margin_y", 0.0);
                pd.spacingRatio = pat.value("spacing_ratio", 1.0);
                if (pat.contains("pivot") && pat["pivot"].is_array() && pat["pivot"].size() == 2) {
                    pd.hasPivot = true;
                    pd.pivot = {pat["pivot"][0].get<double>(), pat["pivot"][1].get<double>()};
                }
                g.patternKind = static_cast<sketch::PatternKind>(go.value("pattern_kind", 0));
                g.patternGuideId = go.value("pattern_guide_id", -1);
                if (go.contains("pattern_suppressed") && go["pattern_suppressed"].is_array()) {
                    for (const auto& v : go["pattern_suppressed"]) {
                        if (v.is_array() && v.size() == 2)
                            g.patternSuppressed.push_back({v[0].get<int>(), v[1].get<int>()});
                    }
                }
                if (go.contains("pattern_flips") && go["pattern_flips"].is_array()) {
                    for (const auto& v : go["pattern_flips"]) {
                        if (v.is_array() && v.size() == 3)
                            g.setInstanceFlip(v[0].get<int>(), v[1].get<int>(),
                                              static_cast<unsigned>(v[2].get<int>()) & 3u);
                    }
                }
                if (go.contains("circ_pattern") && go["circ_pattern"].is_object()) {
                    const nlohmann::json& cp = go["circ_pattern"];
                    sketch::CircPatternDef& cd = g.circPattern;
                    cd.count = cp.value("count", 6);
                    cd.totalAngle = cp.value("total_angle", 360.0);
                    cd.startAngle = cp.value("start_angle", 0.0);
                    cd.radius = cp.value("radius", 50.0);
                    cd.fit = static_cast<sketch::CircPatternFit>(cp.value("fit", 0));
                    cd.direction = static_cast<sketch::PatternDirection>(cp.value("direction", 0));
                    cd.orientation = static_cast<sketch::PatternInstanceOrientation>(
                        cp.value("orientation", 0));
                    cd.instanceAngle = cp.value("instance_angle", 0.0);
                    cd.deformation = readDeformMethod(
                        cp.contains("deform_method"), cp.value("deform_method", std::string()),
                        cp.contains("allow_deformation"), cp.value("allow_deformation", false),
                        sketch::PatternKind::Circular, false);
                    if (cp.contains("center") && cp["center"].is_array()
                        && cp["center"].size() == 2) {
                        cd.hasCenter = true;
                        cd.center = {cp["center"][0].get<double>(), cp["center"][1].get<double>()};
                    }
                }
                if (go.contains("path_pattern") && go["path_pattern"].is_object()) {
                    const nlohmann::json& pp = go["path_pattern"];
                    sketch::PathPatternDef& pd = g.pathPattern;
                    pd.pathEntityIds =
                        pp.value("path_entity_ids", std::vector<int>{});
                    if (pp.contains("seed") && pp["seed"].is_array() && pp["seed"].size() == 2) {
                        pd.seed = {pp["seed"][0].get<double>(), pp["seed"][1].get<double>()};
                    }
                    pd.spacing = pp.value("spacing", 20.0);
                    pd.direction = static_cast<sketch::PatternDirection>(pp.value(
                        "direction", static_cast<int>(sketch::PatternDirection::Symmetric)));
                    pd.orientation = static_cast<sketch::PatternInstanceOrientation>(
                        pp.value("orientation", 0));
                    pd.instanceAngle = pp.value("instance_angle", 0.0);
                    pd.deformation = readDeformMethod(
                        pp.contains("deform_method"), pp.value("deform_method", std::string()),
                        pp.contains("allow_deformation"), pp.value("allow_deformation", false),
                        sketch::PatternKind::Path, false);
                    pd.instancesAreReal = pp.value("instances_are_real", true);
                    pd.tessellation = pp.value("tessellation", 0.05);
                    pd.tolerance = pp.value("tolerance", 1e-6);
                }
                if (go.contains("mirror_pattern") && go["mirror_pattern"].is_object()) {
                    const nlohmann::json& mp = go["mirror_pattern"];
                    sketch::MirrorPatternDef& md = g.mirrorPattern;
                    if (mp.contains("center") && mp["center"].is_array()
                        && mp["center"].size() == 2) {
                        md.center = {mp["center"][0].get<double>(),
                                     mp["center"][1].get<double>()};
                    }
                    md.halfWidth = mp.value("half_width", 0.0);
                    md.halfHeight = mp.value("half_height", 0.0);
                    md.angle = mp.value("angle", 0.0);
                    md.neighbors = static_cast<unsigned>(
                        mp.value("neighbors", static_cast<int>(sketch::MirrorE)));
                    if (mp.contains("line_ids") && mp["line_ids"].is_array()) {
                        const std::vector<int> lv = mp["line_ids"].get<std::vector<int>>();
                        for (std::size_t i = 0; i < 4 && i < lv.size(); ++i)
                            md.lineIds[i] = lv[i];
                    }
                    md.axisLineId = mp.value("axis_line_id", -1);
                }
                if (go.contains("radial_mirror_pattern")
                    && go["radial_mirror_pattern"].is_object()) {
                    const nlohmann::json& rp = go["radial_mirror_pattern"];
                    sketch::RadialMirrorPatternDef& rd = g.radialMirrorPattern;
                    if (rp.contains("center") && rp["center"].is_array()
                        && rp["center"].size() == 2) {
                        rd.center = {rp["center"][0].get<double>(),
                                     rp["center"][1].get<double>()};
                    }
                    rd.innerRadius = rp.value("inner_radius", 0.0);
                    rd.outerRadius = rp.value("outer_radius", 0.0);
                    rd.startAngle = rp.value("start_angle", 0.0);
                    rd.sweep = rp.value("sweep", 0.0);
                    rd.neighbors = static_cast<unsigned>(
                        rp.value("neighbors", static_cast<int>(
                            sketch::RadialMirrorPatternDef{}.neighbors)));
                    rd.deformation = readDeformMethod(
                        rp.contains("deform_method"), rp.value("deform_method", std::string()),
                        rp.contains("allow_deformation"), rp.value("allow_deformation", true),
                        sketch::PatternKind::RadialMirror, true);
                    if (rp.contains("edge_ids") && rp["edge_ids"].is_array()) {
                        const std::vector<int> ev = rp["edge_ids"].get<std::vector<int>>();
                        for (std::size_t i = 0; i < 4 && i < ev.size(); ++i)
                            rd.edgeIds[i] = ev[i];
                    }
                    rd.axisArcId = rp.value("axis_arc_id", -1);
                    rd.axisEdge = rp.value("axis_edge", static_cast<int>(sketch::MirrorEdgeRight));
                    rd.centerPointId = rp.value("center_point_id", -1);
                }
            }
            sketch.groups.push_back(g);
        }
    }

    // Deserialize background image
    if (json.contains("background_image")) {
        const auto& bg = json["background_image"];

        sketch.backgroundImage.enabled = bg.value("enabled", false);
        sketch.backgroundImage.storage = static_cast<sketch::BackgroundStorage>(
            bg.value("storage", 0));
        sketch.backgroundImage.filePath = bg.value("file_path", std::string{});
        sketch.backgroundImage.mimeType = bg.value("mime_type", std::string{});

        // Position and size
        sketch.backgroundImage.position = Point2D(
            bg.value("position_x", 0.0),
            bg.value("position_y", 0.0));
        sketch.backgroundImage.width = bg.value("width", 100.0);
        sketch.backgroundImage.height = bg.value("height", 100.0);
        sketch.backgroundImage.rotation = bg.value("rotation", 0.0);

        // Display options
        sketch.backgroundImage.opacity = bg.value("opacity", 0.5);
        sketch.backgroundImage.lockAspectRatio = bg.value("lock_aspect_ratio", true);
        sketch.backgroundImage.grayscale = bg.value("grayscale", false);
        sketch.backgroundImage.contrast = bg.value("contrast", 1.0);
        sketch.backgroundImage.brightness = bg.value("brightness", 0.0);

        // Calibration
        sketch.backgroundImage.calibrated = bg.value("calibrated", false);
        sketch.backgroundImage.calibrationScale = bg.value("calibration_scale", 1.0);

        // Embedded image data
        if (bg.contains("image_data")) {
            std::string encoded = bg["image_data"].get<std::string>();
            sketch.backgroundImage.imageData = hobbycad::base64Decode(encoded);
        }
    }

    return sketch;
}

// ---- JSON Serialization: Parameters ----

nlohmann::json Project::parametersToJson() const
{
    nlohmann::json obj;
    nlohmann::json params = nlohmann::json::array();

    for (const auto& param : m_parameters) {
        nlohmann::json p;
        p["design_id"] = param.designId;
        p["name"] = param.name;
        p["expression"] = param.expression;
        p["value"] = param.value;
        p["unit"] = param.unit;
        p["comment"] = param.comment;
        p["is_user_param"] = param.isUserParam;
        if (param.isReference) {
            p["is_reference"] = true;
            if (!param.referenceSource.empty())
                p["reference_source"] = param.referenceSource;
        }
        params.push_back(p);
    }

    obj["parameters"] = params;
    return obj;
}

void Project::parametersFromJson(const nlohmann::json& json)
{
    m_parameters.clear();
    if (!json.contains("parameters")) return;

    for (const auto& p : json["parameters"]) {
        ParameterData param;
        param.designId = p.value("design_id", 1);
        param.name = p.value("name", std::string{});
        param.expression = p.value("expression", std::string{});
        param.value = p.value("value", 0.0);
        param.unit = p.value("unit", std::string{});
        param.comment = p.value("comment", std::string{});
        param.isUserParam = p.value("is_user_param", true);
        param.isReference = p.value("is_reference", false);
        param.referenceSource = p.value("reference_source", std::string{});
        m_parameters.push_back(param);
    }
}

// ---- JSON Serialization: Features ----

static std::string featureTypeToString(FeatureType type)
{
    switch (type) {
    case FeatureType::Origin:    return "Origin";
    case FeatureType::Sketch:    return "Sketch";
    case FeatureType::Extrude:   return "Extrude";
    case FeatureType::Revolve:   return "Revolve";
    case FeatureType::Fillet:    return "Fillet";
    case FeatureType::Chamfer:   return "Chamfer";
    case FeatureType::Hole:      return "Hole";
    case FeatureType::Mirror:    return "Mirror";
    case FeatureType::Pattern:   return "Pattern";
    case FeatureType::Box:       return "Box";
    case FeatureType::Cylinder:  return "Cylinder";
    case FeatureType::Sphere:    return "Sphere";
    case FeatureType::Move:      return "Move";
    case FeatureType::Join:      return "Join";
    case FeatureType::Cut:       return "Cut";
    case FeatureType::Intersect: return "Intersect";
    }
    return "Unknown";
}

static FeatureType featureTypeFromString(const std::string& str)
{
    if (str == "Origin")    return FeatureType::Origin;
    if (str == "Sketch")    return FeatureType::Sketch;
    if (str == "Extrude")   return FeatureType::Extrude;
    if (str == "Revolve")   return FeatureType::Revolve;
    if (str == "Fillet")    return FeatureType::Fillet;
    if (str == "Chamfer")   return FeatureType::Chamfer;
    if (str == "Hole")      return FeatureType::Hole;
    if (str == "Mirror")    return FeatureType::Mirror;
    if (str == "Pattern")   return FeatureType::Pattern;
    if (str == "Box")       return FeatureType::Box;
    if (str == "Cylinder")  return FeatureType::Cylinder;
    if (str == "Sphere")    return FeatureType::Sphere;
    if (str == "Move")      return FeatureType::Move;
    if (str == "Join")      return FeatureType::Join;
    if (str == "Cut")       return FeatureType::Cut;
    if (str == "Intersect") return FeatureType::Intersect;
    return FeatureType::Origin;
}

nlohmann::json Project::featuresToJson() const
{
    nlohmann::json obj;
    nlohmann::json features = nlohmann::json::array();

    for (const auto& feature : m_features) {
        nlohmann::json f;
        f["id"] = feature.id;
        f["type"] = featureTypeToString(feature.type);
        f["name"] = feature.name;
        if (!feature.properties.empty()) {
            f["properties"] = feature.properties;
        }
        features.push_back(f);
    }

    obj["features"] = features;
    return obj;
}

void Project::featuresFromJson(const nlohmann::json& json)
{
    m_features.clear();
    if (!json.contains("features")) return;

    for (const auto& f : json["features"]) {
        FeatureData feature;
        feature.id = f.value("id", 0);
        feature.type = featureTypeFromString(f.value("type", std::string{"Origin"}));
        feature.name = f.value("name", std::string{});
        if (f.contains("properties")) {
            feature.properties = f["properties"];
        }
        m_features.push_back(feature);
    }
}

// ---- Manifest ----

nlohmann::json Project::manifestToJson() const
{
    nlohmann::json obj;

    // Version info
    obj["hobbycad_version"] = std::string(HOBBYCAD_VERSION);
    obj["format_version"] = FORMAT_VERSION;

    // Metadata
    obj["project_name"] = m_name;
    obj["author"] = m_author;
    obj["description"] = m_description;
    obj["units"] = m_units;
    obj["created"] = m_created;
    obj["project_id"] = m_projectId;
    obj["next_feature_id"] = nextFeatureId();
    obj["modified"] = m_modified_time;

    // File references
    {
        nlohmann::json geoArr = nlohmann::json::array();
        for (const auto& f : m_geometryFiles) {
            geoArr.push_back(f);
        }
        obj["geometry"] = geoArr;
    }
    {
        nlohmann::json cpArr = nlohmann::json::array();
        for (const auto& f : m_constructionPlaneFiles) {
            cpArr.push_back(f);
        }
        obj["construction_planes"] = cpArr;
    }
    {
        nlohmann::json npArr = nlohmann::json::array();
        for (const auto& np : m_namedPoints) {
            nlohmann::json o;
            o["design_id"] = np.designId;
            o["name"] = np.name;
            o["x"] = np.xExpr;
            o["y"] = np.yExpr;
            o["z"] = np.zExpr;
            npArr.push_back(o);
        }
        obj["named_points"] = npArr;
    }
    {
        nlohmann::json skArr = nlohmann::json::array();
        for (const auto& f : m_sketchFiles) {
            skArr.push_back(f);
        }
        obj["sketches"] = skArr;
    }

    // See the Qt path: designs are always listed, single or not.
    {
        nlohmann::json designs = nlohmann::json::array();
        for (const DesignData& d : m_designs) {
            nlohmann::json o;
            o["id"] = d.id;
            o["name"] = d.name;
            o["path"] = d.pathPrefix;
            designs.push_back(o);
        }
        obj["designs"] = designs;
        obj["active_design"] = m_activeDesignId;
    }
    obj["parameters"] = "features/parameters.json";
    obj["features"] = "features/feature_tree.json";

    // Foreign files (non-CAD content tracked by the project)
    if (!m_foreignFiles.empty()) {
        nlohmann::json foreignArr = nlohmann::json::array();
        for (const auto& file : m_foreignFiles) {
            if (file.description.empty() && file.category.empty()) {
                // Simple string format for minimal entries
                foreignArr.push_back(file.path);
            } else {
                // Object format with metadata
                nlohmann::json fileObj;
                fileObj["path"] = file.path;
                if (!file.description.empty()) {
                    fileObj["description"] = file.description;
                }
                if (!file.category.empty()) {
                    fileObj["category"] = file.category;
                }
                foreignArr.push_back(fileObj);
            }
        }
        obj["foreign_files"] = foreignArr;
    }

    return obj;
}

bool Project::manifestFromJson(const nlohmann::json& json, std::string* errorMsg)
{
    // Check format version
    int formatVersion = json.value("format_version", 0);
    if (formatVersion > FORMAT_VERSION) {
        if (errorMsg) {
            *errorMsg = format(
                "Project was created with a newer version of HobbyCAD (format %d, this version supports %d)",
                formatVersion, FORMAT_VERSION);
        }
        return false;
    }

    // Metadata
    m_name = json.value("project_name", std::string{});
    m_author = json.value("author", std::string{});
    m_description = json.value("description", std::string{});
    m_units = json.value("units", std::string{"mm"});
    m_created = json.value("created", std::string{});
    m_projectId = json.value("project_id", std::string{});
    m_featureIdFloor = std::max(1, json.value("next_feature_id", 1));

    // See the Qt path: an absent list means one design, not an old format.
    m_designs.clear();
    if (json.contains("designs")) {
        for (const auto& o : json["designs"]) {
            DesignData d;
            d.id = o.value("id", 1);
            d.name = o.value("name", std::string{});
            d.pathPrefix = o.value("path", std::string{});
            m_designs.push_back(d);
        }
    }
    if (m_designs.empty()) {
        DesignData only;
        only.id = 1;
        only.name = "Design1";
        m_designs.push_back(only);
    }
    m_activeDesignId = json.value("active_design", m_designs.front().id);
    m_modified_time = json.value("modified", std::string{});

    // File references
    m_geometryFiles.clear();
    if (json.contains("geometry")) {
        for (const auto& val : json["geometry"]) {
            m_geometryFiles.push_back(val.get<std::string>());
        }
    }

    m_constructionPlaneFiles.clear();
    if (json.contains("construction_planes")) {
        for (const auto& val : json["construction_planes"]) {
            m_constructionPlaneFiles.push_back(val.get<std::string>());
        }
    }

    m_namedPoints.clear();
    if (json.contains("named_points")) {
        for (const auto& o : json["named_points"]) {
            NamedPointData np;
            np.designId = o.value("design_id", 0);
            np.name = o.value("name", std::string());
            np.xExpr = o.value("x", std::string());
            np.yExpr = o.value("y", std::string());
            np.zExpr = o.value("z", std::string());
            m_namedPoints.push_back(np);
        }
    }

    m_sketchFiles.clear();
    if (json.contains("sketches")) {
        for (const auto& val : json["sketches"]) {
            m_sketchFiles.push_back(val.get<std::string>());
        }
    }

    // Foreign files
    m_foreignFiles.clear();
    if (json.contains("foreign_files")) {
        for (const auto& val : json["foreign_files"]) {
            ForeignFileData file;
            if (val.is_string()) {
                // Simple string format
                file.path = val.get<std::string>();
            } else if (val.is_object()) {
                // Object format with metadata
                file.path = val.value("path", std::string{});
                file.description = val.value("description", std::string{});
                file.category = val.value("category", std::string{});
            }
            if (!file.path.empty()) {
                m_foreignFiles.push_back(file);
            }
        }
    }

    return true;
}

// ---- File I/O: Save ----

bool Project::saveManifest(const std::string& dir, std::string* errorMsg)
{
    // Manifest is named after the project: my_widget/my_widget.hcad
    namespace fs = std::filesystem;
    std::string dirName = fs::path(dir).filename().string();
    std::string manifestName = dirName + ".hcad";
    std::string path = (fs::path(dir) / manifestName).string();

    return writeJsonFile(path, manifestToJson(), errorMsg);
}

bool Project::saveConstructionPlanes(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;
    m_constructionPlaneFiles.clear();

    for (size_t i = 0; i < m_constructionPlanes.size(); ++i) {
        // Named by id, like sketches and bodies: deleting one plane must
        // not shift every later plane's contents into a different file,
        // and a sketch referencing plane 3 must keep finding plane 3.
        const ConstructionPlaneData& plane = m_constructionPlanes[i];
        std::string relPath = designPathPrefix(plane.designId)
                            + format("construction/plane_%d.json", plane.id);
        std::string fullPath = (fs::path(dir) / relPath).string();

        if (!writeJsonFile(fullPath, constructionPlaneToJson(m_constructionPlanes[i]), errorMsg))
            return false;
        m_constructionPlaneFiles.push_back(relPath);
    }

    return true;
}

bool Project::saveSketches(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;
    m_sketchFiles.clear();

    for (size_t i = 0; i < m_sketches.size(); ++i) {
        std::string relPath = sketchRelPath(m_sketches[i], i,
                                           designPathPrefix(m_sketches[i].designId));
        std::string fullPath = (fs::path(dir) / relPath).string();

        if (!writeJsonFile(fullPath, sketchToJson(m_sketches[i]), errorMsg))
            return false;
        m_sketchFiles.push_back(relPath);
    }

    return true;
}

bool Project::saveParameters(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;
    std::string path = (fs::path(dir) / "features" / "parameters.json").string();
    return writeJsonFile(path, parametersToJson(), errorMsg);
}

bool Project::saveFeatures(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;
    std::string path = (fs::path(dir) / "features" / "feature_tree.json").string();
    return writeJsonFile(path, featuresToJson(), errorMsg);
}

// ---- File I/O: Load ----

bool Project::loadManifestFile(const std::string& manifestPath, std::string* errorMsg)
{
    auto json = readJsonFile(manifestPath, errorMsg);
    if (json.is_null()) return false;
    return manifestFromJson(json, errorMsg);
}

bool Project::loadConstructionPlanes(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    m_constructionPlanes.clear();

    for (const std::string& relPath : m_constructionPlaneFiles) {
        std::string fullPath = (fs::path(dir) / relPath).string();
        if (!fs::exists(fullPath)) {
            continue;
        }

        auto json = readJsonFile(fullPath, errorMsg);
        if (json.is_null()) return false;

        m_constructionPlanes.push_back(constructionPlaneFromJson(json));
    }

    return true;
}

bool Project::loadSketches(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    m_sketches.clear();

    for (const std::string& relPath : m_sketchFiles) {
        std::string fullPath = (fs::path(dir) / relPath).string();
        if (!fs::exists(fullPath)) {
            continue;
        }

        auto json = readJsonFile(fullPath, errorMsg);
        if (json.is_null()) return false;

        m_sketches.push_back(sketchFromJson(json));
    }

    return true;
}

bool Project::loadParameters(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    std::string path = (fs::path(dir) / "features" / "parameters.json").string();
    if (!fs::exists(path)) {
        // Parameters file is optional
        return true;
    }

    auto json = readJsonFile(path, errorMsg);
    if (json.is_null()) return false;

    parametersFromJson(json);
    return true;
}

bool Project::loadFeatures(const std::string& dir, std::string* errorMsg)
{
    namespace fs = std::filesystem;

    std::string path = (fs::path(dir) / "features" / "feature_tree.json").string();
    if (!fs::exists(path)) {
        // Features file is optional
        return true;
    }

    auto json = readJsonFile(path, errorMsg);
    if (json.is_null()) return false;

    featuresFromJson(json);
    return true;
}

#endif  // HOBBYCAD_HAS_QT

}  // namespace hobbycad
