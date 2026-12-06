#include "native.h"
#include "step.h"
#include "zip.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ifcparse/file.h>
#include <ifcparse/instance_data.h>
#include <ifcparse/logger.h>
#include <map>
#include <plugin/plugin.h>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef BC_IFC_PLUGIN_DIRECTORY
#define BC_IFC_PLUGIN_DIRECTORY "/opt/carbon/lib"
#endif
namespace {
struct Raw {
    std::uint32_t id;
    std::size_t start, length;
    std::string type;
};
struct Limit : std::exception {};
struct Invalid : std::exception {};
void *zip_allocate(void *, std::size_t size) {
    return std::malloc(size);
}
void zip_release(void *, void *bytes) {
    std::free(bytes);
}
bool ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
std::map<std::uint32_t, Raw> scan(const DpNative &p) {
    std::map<std::uint32_t, Raw> out;
    DpStepView b{p.bytes, p.length};
    bool data = false, ended = false;
    std::size_t i = 0;
    if (p.length < 15 || std::memcmp(p.bytes, "ISO-10303-21;", 13) || std::memchr(p.bytes, 0, p.length))
        throw Invalid{};
    while (i < p.length) {
        char c = p.bytes[i];
        if (c == '\'' || c == '"') {
            char q = c;
            ++i;
            bool end = false;
            while (i < p.length) {
                if (p.bytes[i++] == q) {
                    if (i < p.length && p.bytes[i] == q) {
                        ++i;
                        continue;
                    }
                    end = true;
                    break;
                }
            }
            if (!end)
                throw Invalid{};
            continue;
        }
        if (c == '/' && i + 1 < p.length && p.bytes[i + 1] == '*') {
            i += 2;
            while (i + 1 < p.length && !(p.bytes[i] == '*' && p.bytes[i + 1] == '/'))
                ++i;
            if (i + 1 >= p.length)
                throw Invalid{};
            i += 2;
            continue;
        }
        if (!data && !ended && i + 5 <= p.length && !std::memcmp(p.bytes + i, "DATA;", 5)) {
            data = true;
            i += 5;
            continue;
        }
        if (data && i + 7 <= p.length && !std::memcmp(p.bytes + i, "ENDSEC;", 7)) {
            ended = true;
            data = false;
            i += 7;
            continue;
        }
        if (data && c == '#') {
            std::size_t end = 0;
            std::uint32_t id = 0;
            DpStepView type{};
            if (!ds_record_end(b, i, &end) || !ds_identity({p.bytes + i, end - i}, &id, &type))
                throw Invalid{};
            if (out.size() >= 100000)
                throw Limit{};
            Raw raw{id, i, end - i, std::string(type.data, type.length)};
            if (!out.emplace(id, std::move(raw)).second)
                throw Invalid{};
            i = end;
            continue;
        }
        if (data && !ws(c))
            throw Invalid{};
        ++i;
    }
    if (!ended || out.empty())
        throw Invalid{};
    return out;
}
std::string text(const express::entity &e, const std::string &key) {
    auto value = e.get(key);
    return value.isNull() ? std::string() : static_cast<std::string>(value);
}
express::entity ref(const express::entity &e, const std::string &key) {
    auto value = e.get(key);
    if (value.isNull())
        return {};
    return static_cast<express::base>(value).as<express::entity>();
}
std::vector<express::entity> refs(const express::entity &e, const std::string &key) {
    auto value = e.get(key);
    std::vector<express::entity> out;
    if (value.isNull())
        return out;
    for (const auto &v : static_cast<std::vector<express::base>>(value)) {
        auto x = v.as<express::entity>();
        if (!x)
            throw Invalid{};
        out.push_back(x);
    }
    return out;
}
bool maybe_string(yyjson_mut_doc *d, yyjson_mut_val *v, const char *k, const std::string &s) {
    return s.empty() ? yyjson_mut_obj_add_null(d, v, k) : dn_stringn(d, v, k, s.data(), s.size());
}
yyjson_mut_val *record(DpNative &p, const Raw &raw, const express::entity &entity, const char *kind) {
    if (yyjson_mut_arr_size(p.records) >= p.max_records || raw.length > 65536 ||
        raw.length > p.max_text - p.text_bytes)
        throw Limit{};
    auto *v = yyjson_mut_obj(p.doc);
    std::string path = "ifc-step:#" + std::to_string(raw.id);
    const auto &type = entity.declaration().name();
    bool ok = v && dn_string(p.doc, v, "kind", kind) && dn_number(p.doc, v, "step_id", raw.id) &&
              dn_string(p.doc, v, "ifc_class", type.c_str()) &&
              dn_number(p.doc, v, "source_start", raw.start) &&
              dn_number(p.doc, v, "source_length", raw.length) &&
              dn_stringn(p.doc, v, "source_step", p.bytes + raw.start, raw.length) &&
              dn_string(p.doc, v, "path", path.c_str());
    if (!ok)
        throw Limit{};
    p.text_bytes += raw.length;
    return v;
}
bool is(const express::entity &e, const ifcopenshell::file &f, const char *name) {
    auto *type = f.schema()->declaration_by_name(name);
    return type && e.declaration().is(*type);
}
int extract(DpNative &p) {
    auto raw = scan(p);
    ifcopenshell::plugin::set_search_paths({BC_IFC_PLUGIN_DIRECTORY});
    ifcopenshell::logger logger;
    logger.set_output(static_cast<std::ostream *>(nullptr), static_cast<std::ostream *>(nullptr));
    logger.output_format(ifcopenshell::logger::FMT_INMEMORY);
    ifcopenshell::file file(p.bytes, static_cast<int>(p.length), logger);
    if (!file.good() || !file.schema())
        throw Invalid{};
    auto schema = file.schema()->name();
    if (schema != "IFC2X3" && schema != "IFC4")
        throw Invalid{};
    if (logger.max_severity() >= ifcopenshell::logger::LOG_ERROR)
        throw Invalid{};
    std::set<std::string> guids;
    bool duplicate = false;
    auto entity_record = [&](const express::entity &entity) {
        const auto it = raw.find(entity.id());
        if (it == raw.end())
            throw Invalid{};
        auto *v = record(p, it->second, entity, is(entity, file, "IfcElement") ? "ifc_element" : "ifc_entity");
        std::string guid, name;
        if (is(entity, file, "IfcRoot"))
            guid = text(entity, "GlobalId");
        if (entity.declaration().as_entity()->attribute_index("Name") >= 0) {
            auto a = entity.get("Name");
            if (a.type() == ifcopenshell::Argument_STRING)
                name = static_cast<std::string>(a);
        }
        if (!guid.empty() && !guids.insert(guid).second)
            duplicate = true;
        if (!maybe_string(p.doc, v, "global_id", guid) || !maybe_string(p.doc, v, "name", name) ||
            !yyjson_mut_arr_append(p.records, v))
            throw Limit{};
    };
    /* Preserve exact source entities relevant to element identity and source
     * units. Geometry and unit normalization deliberately have no writer here. */
    std::set<std::uint32_t> selected;
    const char *types[] = {"IfcProduct", "IfcProject", "IfcUnitAssignment", "IfcNamedUnit",
                           "IfcMeasureWithUnit", "IfcDerivedUnit", "IfcDerivedUnitElement",
                           "IfcDimensionalExponents", "IfcMaterial", "IfcMaterialLayer",
                           "IfcMaterialLayerSet", "IfcMaterialLayerSetUsage", "IfcMaterialList",
                           "IfcRelAssociatesMaterial", "IfcSystem", "IfcRelAssignsToGroup"};
    for (const auto *type : types)
        for (const auto &base : file.instances_by_type(type))
            selected.insert(base.id());
    if (schema == "IFC4") {
        const char *material_types[] = {"IfcMaterialProfile", "IfcMaterialProfileSet", "IfcMaterialProfileSetUsage",
                                        "IfcMaterialConstituent", "IfcMaterialConstituentSet"};
        for (const auto *type : material_types)
            for (const auto &base : file.instances_by_type(type))
                selected.insert(base.id());
    }
    for (const auto &base : file.instances_by_type("IfcRelAssociatesMaterial")) {
        auto relation = base.as<express::entity>();
        for (const auto &owner : refs(relation, "RelatedObjects"))
            selected.insert(owner.id());
    }
    for (const auto &base : file.instances_by_type("IfcRelDefinesByProperties")) {
        auto relation = base.as<express::entity>();
        auto set = ref(relation, "RelatingPropertyDefinition");
        if (!set || !is(set, file, "IfcElementQuantity"))
            continue;
        selected.insert(relation.id());
        selected.insert(set.id());
        for (const auto &owner : refs(relation, "RelatedObjects"))
            selected.insert(owner.id());
    }
    for (auto id : selected)
        entity_record(file.instance_by_id(static_cast<int>(id)).as<express::entity>());
    for (const auto &base : file.instances_by_type("IfcRelDefinesByProperties")) {
        auto relation = base.as<express::entity>();
        auto set = ref(relation, "RelatingPropertyDefinition");
        if (!set || !is(set, file, "IfcElementQuantity"))
            continue;
        auto owners = refs(relation, "RelatedObjects");
        auto quantities = refs(set, "Quantities");
        for (const auto &q : quantities) {
            const char *attribute = nullptr;
            const auto &type = q.declaration().name();
            if (type == "IfcQuantityVolume")
                attribute = "VolumeValue";
            else if (type == "IfcQuantityArea")
                attribute = "AreaValue";
            else if (type == "IfcQuantityLength")
                attribute = "LengthValue";
            else if (type == "IfcQuantityWeight")
                attribute = "WeightValue";
            else if (type == "IfcQuantityCount")
                attribute = "CountValue";
            else if (type == "IfcQuantityTime")
                attribute = "TimeValue";
            if (!attribute)
                continue;
            const auto found = raw.find(q.id());
            if (found == raw.end())
                throw Invalid{};
            auto index = q.declaration().as_entity()->attribute_index(attribute);
            DpStepView value{};
            if (index < 0 || !ds_argument({p.bytes + found->second.start, found->second.length},
                                          static_cast<std::size_t>(index), &value))
                throw Invalid{};
            auto unit = ref(q, "Unit");
            for (const auto &owner : owners) {
                auto *v = record(p, found->second, q, "ifc_property");
                std::string guid = is(owner, file, "IfcRoot") ? text(owner, "GlobalId") : std::string();
                auto setname = text(set, "Name"), name = text(q, "Name");
                bool ok = dn_number(p.doc, v, "owner_step_id", owner.id()) &&
                          maybe_string(p.doc, v, "owner_global_id", guid) &&
                          dn_number(p.doc, v, "property_set_step_id", set.id()) &&
                          dn_string(p.doc, v, "property_set_name", setname.c_str()) &&
                          dn_string(p.doc, v, "property_name", name.c_str()) &&
                          dn_string(p.doc, v, "value_attribute", attribute) &&
                          dn_number(p.doc, v, "value_attribute_index", static_cast<std::size_t>(index)) &&
                          dn_stringn(p.doc, v, "raw_value", value.data, value.length) &&
                          (unit ? dn_number(p.doc, v, "unit_step_id", unit.id())
                                : yyjson_mut_obj_add_null(p.doc, v, "unit_step_id")) &&
                          dn_number(p.doc, v, "relationship_step_id", relation.id()) &&
                          yyjson_mut_arr_append(p.records, v);
                if (!ok)
                    throw Limit{};
            }
        }
    }
    if (logger.max_severity() >= ifcopenshell::logger::LOG_ERROR)
        throw Invalid{};
    bool ok = dn_number(p.doc, p.root, "page_count", 0) &&
              dn_string(p.doc, p.root, "schema", schema.c_str()) &&
              dn_issue(&p, "IFC_GEOMETRY_NOT_PROCESSED", "warning",
                       "IfcOpenShell parsed STEP identities, source unit records and explicit QTO "
                       "relationships. No tessellation, net/gross geometry, opening subtraction, "
                       "georeferencing transformation or ModelRevision was fabricated.") &&
              dn_issue(&p, "IFC_QUANTITY_NORMALIZATION_REQUIRED", "warning",
                       "QTO values retain their exact original STEP numeric lexeme, owner GUID, property "
                       "set, value attribute and explicit unit reference. A null unit reference requires "
                       "resolution through the exact project unit assignment. No normalized "
                       "QuantityObservation, selection or material use is accepted automatically.");
    if (duplicate)
        ok = ok && dn_issue(&p, "IFC_DUPLICATE_GUID", "blocking",
                            "Multiple source elements have the same GlobalId. Distinct STEP identities and "
                            "original records were preserved; resolve identity ambiguity before publishing "
                            "active model quantities.");
    if (logger.max_severity() >= ifcopenshell::logger::LOG_WARNING)
        ok =
            ok && dn_issue(&p, "IFC_PARSER_WARNING", "warning",
                           "IfcOpenShell reported a source warning. The original file remains authoritative; "
                           "inspect its schema/reference validity before normalizing quantities.");
    if (!ok)
        throw Limit{};
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    DpNative p;
    if (!dn_init(&p, argc, argv, "ifc", "ifcopenshell", "0.9.0post1"))
        return dn_end(&p, 2);
    int result = 0;
    try {
        if (dz_signature(p.bytes, p.length)) {
            DpZip decoded{};
            DpZipAllocator allocator{nullptr, zip_allocate, zip_release};
            result = dz_decode(p.bytes, p.length, 16u * 1024u * 1024u, &allocator, &decoded);
            if (result == 5)
                result = 3;
            if (!result) {
                char hash[65];
                auto *container = yyjson_mut_obj(p.doc);
                bool ok = container && dn_hash(decoded.bytes, decoded.length, hash) &&
                          dn_string(p.doc, container, "format", "ifczip") &&
                          dn_string(p.doc, container, "entry_name", decoded.name) &&
                          dn_string(p.doc, container, "entry_sha256", hash) &&
                          dn_number(p.doc, container, "entry_byte_length", decoded.length) &&
                          yyjson_mut_obj_add_val(p.doc, p.root, "container", container) &&
                          dn_issue(&p, "IFCZIP_ENTRY_SOURCE_BINDING", "warning",
                                   "One bounded regular IFC member was decoded in memory. The original "
                                   "archive SHA remains the source identity; STEP offsets refer to the "
                                   "named member, whose exact byte length, SHA and CRC were checked. No "
                                   "filesystem extraction or external reference was performed.");
                if (!ok)
                    result = 3;
                else {
                    std::free(p.bytes);
                    p.bytes = decoded.bytes;
                    p.length = decoded.length;
                    decoded.bytes = nullptr;
                }
                dz_release(&allocator, &decoded);
            }
        }
        if (!result)
            result = extract(p);
    } catch (const Limit &) {
        result = 3;
    } catch (const std::bad_alloc &) {
        result = 3;
    } catch (const std::exception &) {
        result = 2;
    } catch (...) {
        result = 2;
    }
    return dn_end(&p, result);
}
