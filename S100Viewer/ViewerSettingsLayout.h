#pragma once
#include <algorithm>
#include <istream>
#include <map>
#include <ostream>
#include <string>
#include <vector>

// Viewer-only INI layout. Preserve user values and migrate legacy scopes on save.
struct ViewerSettingsDocument {
    using Values = std::map<std::string, std::string>;
    std::map<std::string, Values> values;
    std::vector<std::string> sourceOrder;

    static std::string Trim(const std::string& text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }
    static bool IsSource(const std::string& section) {
        return section.size()>12 && section.substr(4,8)==".Source." && (section.substr(0,4)=="S101"||section.substr(0,4)=="S102"||section.substr(0,4)=="S104"||section.substr(0,4)=="S111"||section.substr(0,4)=="S124");
    }
    static std::string SectionFor(const std::string& key) {
        if (key == "world_shp" || key == "data_root" || key == "prepared_cache_enabled" ||
            key == "prepared_cache_maximum_mebibytes" || key == "prepared_cache_directory") return "MAIN";
        if (key == "projection_data_root") return "PROJ";
        if (key == "part15_trust_root" || key == "sources" || key == "S101_feature_catalogue" || key == "S101_portrayal_catalogue" ||
            key == "S101_data_root" || key == "S101_update_data_root" || key == "S101_permit" ||
            key == "S101_permit_signature" || key == "S101_protected") return "S101";
        if (key == "S102_data_root" || key == "S102_portrayal_catalogue") return "S102";
        if (key.compare(0,5,"S111_")==0 && (key=="S111_data_root"||key=="S111_feature_catalogue"||key=="S111_allow_unsigned_plaintext"||key=="S111_allow_legacy_1_0")) return "S111";
        if (key == "S104_data_root" || key == "S104_feature_catalogue" ||
            key == "S104_allow_unsigned_plaintext" || key == "S104_time_unix_seconds") return "S104";
        if (key == "render_backend" || key == "view_center_latitude" || key == "view_center_longitude" ||
            key == "view_scale" || key == "depth_four_shades" || key == "depth_safety_depth_meters" ||
            key == "depth_shallow_contour_meters" || key == "depth_safety_contour_meters" ||
            key == "depth_deep_contour_meters") return "Viewer";
        if (key == "dll_path" || key == "enc_data_root" || key == "program_data_root") return "S57";
        return {};
    }
    bool Read(std::istream& input) {
        values.clear(); sourceOrder.clear();
        std::map<std::string, std::map<std::string, int>> priority;
        std::string section, line;
        bool firstLine = true;
        while (std::getline(input, line)) {
            if (firstLine && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
            firstLine = false;
            line = Trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            if (line.front() == '[') {
                if (line.back() != ']') return false;
                section = Trim(line.substr(1, line.size() - 2));
                if (section != "MAIN" && section != "PROJ" && section != "S101" &&
                    section != "S102" && section != "S104" && section != "S111" && section != "S124" && section != "S57" && section != "Viewer" && !IsSource(section)) return false;
                if (IsSource(section) && std::find(sourceOrder.begin(), sourceOrder.end(), section) == sourceOrder.end())
                    sourceOrder.push_back(section);
                continue;
            }
            const auto separator = line.find('=');
            if (separator == std::string::npos) return false;
            auto key = Trim(line.substr(0, separator));
            const auto value = Trim(line.substr(separator + 1));
            if (key.empty()) return false;
            if (key == "S101_credentials" || (key == "credentials" && section.rfind("S101.Source.", 0) == 0)) continue;
            // Accept the singular spelling, but keep the established SDK host key on save.
            if (key == "prepared_cache_enable") key = "prepared_cache_enabled";
            if (IsSource(section)) {
                if (!values[section].emplace(key, value).second) return false;
                continue;
            }
            const auto canonical = key=="sources" && (section=="S102"||section=="S104"||section=="S111"||section=="S124") ? section : SectionFor(key);
            if (canonical.empty()) return false;
            if (!section.empty() && section != "Viewer" && section != canonical) return false;
            if (key == "sources" && section != "S101" && section!="S102" && section!="S104" && section!="S111" && section!="S124") return false;
            const int rank = section == canonical ? 2 : (section == "Viewer" ? 1 : 0);
            auto& seen = priority[canonical];
            const auto previous = seen.find(key);
            if (previous != seen.end()) {
                if (previous->second == rank) return false;
                if (previous->second > rank) continue;
            }
            seen[key] = rank;
            values[canonical][key] = value;
        }
        return input.eof() && !input.bad();
    }
    bool Write(std::ostream& output) const {
        const auto emit = [&](const std::string& section, const std::vector<std::string>& order) {
            output << '[' << section << "]\n";
            const auto group = values.find(section);
            if (group != values.end()) {
                for (const auto& key : order) {
                    const auto found = group->second.find(key);
                    if (found != group->second.end()) output << key << '=' << found->second << '\n';
                }
                for (const auto& entry : group->second)
                    if (std::find(order.begin(), order.end(), entry.first) == order.end())
                        output << entry.first << '=' << entry.second << '\n';
            }
            output << '\n';
        };
        emit("MAIN", {"world_shp", "prepared_cache_enabled", "prepared_cache_maximum_mebibytes", "prepared_cache_directory", "data_root"});
        emit("PROJ", {"projection_data_root"});
        emit("S101", {"S101_feature_catalogue", "S101_portrayal_catalogue", "part15_trust_root", "sources"});
        const std::vector<std::string> sourceKeys = {"enabled", "catalogue", "update_catalogue", "permit", "permit_signature", "trust_policy"};
        const auto emitSources=[&](const std::string& product){
            auto prefix=product+".Source.";
            const std::vector<std::string> keys=product=="S101"?sourceKeys:std::vector<std::string>{"enabled","format","catalogue","data_path","trust_policy","allow_legacy_1_0"};
            for(auto& section:sourceOrder)if(section.compare(0,prefix.size(),prefix)==0)emit(section,keys);
            for(auto& group:values)if(group.first.compare(0,prefix.size(),prefix)==0&&std::find(sourceOrder.begin(),sourceOrder.end(),group.first)==sourceOrder.end())emit(group.first,keys);
        };
        emitSources("S101");
        emit("S102", {"sources","S102_data_root", "S102_portrayal_catalogue"});
        emitSources("S102");
        emit("S104", {"sources","S104_data_root", "S104_feature_catalogue", "S104_allow_unsigned_plaintext", "S104_time_unix_seconds"});
        emitSources("S104");
        emit("S111", {"sources","S111_data_root","S111_feature_catalogue","S111_allow_unsigned_plaintext","S111_allow_legacy_1_0"});
        emitSources("S111");
        emit("S124", {"sources"});
        emitSources("S124");
        emit("S57", {"dll_path", "enc_data_root", "program_data_root"});
        emit("Viewer", {"render_backend", "view_center_latitude", "view_center_longitude", "view_scale", "depth_four_shades",
            "depth_safety_depth_meters", "depth_shallow_contour_meters", "depth_safety_contour_meters", "depth_deep_contour_meters"});
        return bool(output);
    }
};
