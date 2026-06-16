#pragma once
#include <cstdint>
#include <cmath>

namespace Geo {

const double EARTH_RADIUS_METERS = 6372797.560856;

struct GeoPoint {
    double longitude;
    double latitude;
};

// Encode a (long, lat) into a 52-bit geohash integer
inline uint64_t encode(double longitude, double latitude) {
    double lat_range[2] = {-85.05112878, 85.05112878};
    double long_range[2] = {-180.0, 180.0};
    uint64_t hash = 0;

    for (int i = 0; i < 26; i++) {
        // Longitude bit
        double mid_long = (long_range[0] + long_range[1]) / 2;
        if (longitude >= mid_long) {
            hash = (hash << 1) | 1;
            long_range[0] = mid_long;
        } else {
            hash = (hash << 1) | 0;
            long_range[1] = mid_long;
        }

        // Latitude bit
        double mid_lat = (lat_range[0] + lat_range[1]) / 2;
        if (latitude >= mid_lat) {
            hash = (hash << 1) | 1;
            lat_range[0] = mid_lat;
        } else {
            hash = (hash << 1) | 0;
            lat_range[1] = mid_lat;
        }
    }
    return hash;
}

// Decode a 52-bit geohash integer back to (long, lat)
inline GeoPoint decode(uint64_t hash) {
    double lat_range[2] = {-85.05112878, 85.05112878};
    double long_range[2] = {-180.0, 180.0};

    // Bits are interleaved: long, lat, long, lat...
    // Total 52 bits = 26 long bits, 26 lat bits
    for (int i = 25; i >= 0; i--) {
        // Latitude bit is the LSB
        int lat_bit = (hash >> (2 * i)) & 1;
        int long_bit = (hash >> (2 * i + 1)) & 1;

        double mid_lat = (lat_range[0] + lat_range[1]) / 2;
        if (lat_bit) lat_range[0] = mid_lat;
        else lat_range[1] = mid_lat;

        double mid_long = (long_range[0] + long_range[1]) / 2;
        if (long_bit) long_range[0] = mid_long;
        else long_range[1] = mid_long;
    }

    return { (long_range[0] + long_range[1]) / 2, (lat_range[0] + lat_range[1]) / 2 };
}

// Haversine distance in meters
inline double distance(double lon1, double lat1, double lon2, double lat2) {
    double dlat = (lat2 - lat1) * M_PI / 180.0;
    double dlon = (lon2 - lon1) * M_PI / 180.0;
    lat1 = lat1 * M_PI / 180.0;
    lat2 = lat2 * M_PI / 180.0;

    double a = pow(sin(dlat / 2), 2) + pow(sin(dlon / 2), 2) * cos(lat1) * cos(lat2);
    double c = 2 * atan2(sqrt(a), sqrt(1 - a));
    return EARTH_RADIUS_METERS * c;
}

} // namespace Geo
