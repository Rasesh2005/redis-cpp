#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/database.hpp"
#include "../core/geohash.hpp"
#include "../common/utils.hpp"
#include <mutex>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace Commands {

std::string handle_geoadd(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 5 || (args.size() - 2) % 3 != 0) {
        return RESPBuilder::error("ERR wrong number of arguments for 'geoadd' command");
    }

    std::string key = args[1];
    std::unique_lock lock(g_db.zsets_mutex);
    auto &zs = g_db.zsets[key];

    int added = 0;
    for (size_t i = 2; i < args.size(); i += 3) {
        double longitude, latitude;
        try {
            longitude = std::stod(args[i]);
            latitude = std::stod(args[i + 1]);
        } catch (...) {
            return RESPBuilder::error("ERR value is not a valid float");
        }

        if (longitude < -180 || longitude > 180 || latitude < -85.05112878 || latitude > 85.05112878) {
            return RESPBuilder::error("ERR invalid longitude or latitude");
        }

        std::string member = args[i + 2];
        uint64_t hash = Geo::encode(longitude, latitude);
        double score = static_cast<double>(hash);

        if (zs.dict.count(member)) {
            double old_score = zs.dict[member];
            if (old_score != score) {
                zslDelete(zs.zsl, old_score, member);
                zslInsert(zs.zsl, score, member);
                zs.dict[member] = score;
            }
        } else {
            zslInsert(zs.zsl, score, member);
            zs.dict[member] = score;
            added++;
        }
    }

    return RESPBuilder::integer(added);
}

std::string handle_geopos(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR wrong number of arguments for 'geopos' command");

    std::string key = args[1];
    std::shared_lock lock(g_db.zsets_mutex);
    
    if (!g_db.zsets.count(key)) {
        std::vector<std::string> results;
        for (size_t i = 2; i < args.size(); ++i) {
            results.push_back(RESPBuilder::null_array());
        }
        return RESPBuilder::array(results);
    }

    auto &zs = g_db.zsets[key];
    std::vector<std::string> results;
    
    for (size_t i = 2; i < args.size(); ++i) {
        std::string member = args[i];
        if (zs.dict.count(member)) {
            uint64_t hash = static_cast<uint64_t>(zs.dict[member]);
            Geo::GeoPoint pt = Geo::decode(hash);
            
            std::stringstream ss_long, ss_lat;
            ss_long << std::fixed << std::setprecision(6) << pt.longitude;
            ss_lat << std::fixed << std::setprecision(6) << pt.latitude;
            
            results.push_back(RESPBuilder::array({
                RESPBuilder::bulk_string(ss_long.str()),
                RESPBuilder::bulk_string(ss_lat.str())
            }));
        } else {
            results.push_back(RESPBuilder::null_array());
        }
    }
    return RESPBuilder::array(results);
}

std::string handle_geodist(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 4) return RESPBuilder::error("ERR wrong number of arguments for 'geodist' command");

    std::string key = args[1];
    std::string m1 = args[2];
    std::string m2 = args[3];
    double unit_divisor = 1.0;

    if (args.size() == 5) {
        std::string unit = to_lowercase(args[4]);
        if (unit == "km") unit_divisor = 1000.0;
        else if (unit == "mi") unit_divisor = 1609.34;
        else if (unit == "ft") unit_divisor = 0.3048;
        else if (unit != "m") return RESPBuilder::error("ERR unsupported unit provided. try m, km, ft, mi");
    }

    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key) || !g_db.zsets[key].dict.count(m1) || !g_db.zsets[key].dict.count(m2)) {
        return RESPBuilder::null_bulk_string();
    }

    auto &zs = g_db.zsets[key];
    Geo::GeoPoint p1 = Geo::decode(static_cast<uint64_t>(zs.dict[m1]));
    Geo::GeoPoint p2 = Geo::decode(static_cast<uint64_t>(zs.dict[m2]));

    double d = Geo::distance(p1.longitude, p1.latitude, p2.longitude, p2.latitude);
    return RESPBuilder::bulk_string(std::to_string(d / unit_divisor));
}

std::string handle_georadius(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 6) return RESPBuilder::error("ERR wrong number of arguments for 'georadius' command");

    std::string key = args[1];
    double lon, lat, radius;
    try {
        lon = std::stod(args[2]);
        lat = std::stod(args[3]);
        radius = std::stod(args[4]);
    } catch (...) {
        return RESPBuilder::error("ERR value is not a valid float");
    }

    double unit_multiplier = 1.0;
    std::string unit = to_lowercase(args[5]);
    if (unit == "km") unit_multiplier = 1000.0;
    else if (unit == "mi") unit_multiplier = 1609.34;
    else if (unit == "ft") unit_multiplier = 0.3048;
    else if (unit != "m") return RESPBuilder::error("ERR unsupported unit");

    double radius_m = radius * unit_multiplier;

    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return "*0\r\n";

    auto &zs = g_db.zsets[key];
    std::vector<std::string> result;

    // Simple Linear Scan Implementation for GEORADIUS stage
    // In a production Redis, this would use Geohash boxes to prune the search space.
    auto* cur = zs.zsl->header->level[0].forward;
    while (cur) {
        Geo::GeoPoint p = Geo::decode(static_cast<uint64_t>(cur->score));
        if (Geo::distance(lon, lat, p.longitude, p.latitude) <= radius_m) {
            result.push_back(RESPBuilder::bulk_string(cur->member));
        }
        cur = cur->level[0].forward;
    }

    return RESPBuilder::array(result);
}

std::string handle_geosearch(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 8) return RESPBuilder::error("ERR wrong number of arguments for 'geosearch' command");

    std::string key = args[1];
    double lon = 0, lat = 0, radius = 0;
    
    // Simple parsing for FROMLONLAT and BYRADIUS (the only modes required for the challenge)
    try {
        if (to_lowercase(args[2]) != "fromlonlat") return RESPBuilder::error("ERR syntax error, expected FROMLONLAT");
        lon = std::stod(args[3]);
        lat = std::stod(args[4]);

        if (to_lowercase(args[5]) != "byradius") return RESPBuilder::error("ERR syntax error, expected BYRADIUS");
        radius = std::stod(args[6]);
    } catch (...) {
        return RESPBuilder::error("ERR value is not a valid float or syntax error");
    }

    double unit_multiplier = 1.0;
    std::string unit = to_lowercase(args[7]);
    if (unit == "km") unit_multiplier = 1000.0;
    else if (unit == "mi") unit_multiplier = 1609.34;
    else if (unit == "ft") unit_multiplier = 0.3048;
    else if (unit != "m") return RESPBuilder::error("ERR unsupported unit");

    double radius_m = radius * unit_multiplier;

    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return "*0\r\n";

    auto &zs = g_db.zsets[key];
    std::vector<std::string> result;

    auto* cur = zs.zsl->header->level[0].forward;
    while (cur) {
        Geo::GeoPoint p = Geo::decode(static_cast<uint64_t>(cur->score));
        if (Geo::distance(lon, lat, p.longitude, p.latitude) <= radius_m) {
            result.push_back(RESPBuilder::bulk_string(cur->member));
        }
        cur = cur->level[0].forward;
    }

    return RESPBuilder::array(result);
}

void registerGeo() {
    g_registry.registerHandler("geoadd", handle_geoadd);
    g_registry.registerHandler("geopos", handle_geopos);
    g_registry.registerHandler("geodist", handle_geodist);
    g_registry.registerHandler("georadius", handle_georadius);
    g_registry.registerHandler("geosearch", handle_geosearch);
}

}
