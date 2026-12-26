// unit_converter.h -- Qt-free unit conversion table
// Derived from OPIE/Qtopia calculator (Copyright (C) 2000-2001 Trolltech AS), GNU GPL v2.
#pragma once
#include <string>
#include <vector>

struct ConvType {
    std::string name;            // e.g. "Weight"
    std::string unit[12];        // button labels (empty = unused)
    double ratio[12], pre[12], post[12];
};

class UnitConverter {
public:
    static constexpr int kButtons = 12;      // entries per type
    static constexpr int kChangeable = 10;   // buttons that act as units
    bool parse(const std::string &text);     // false if no types found
    const std::vector<ConvType> &types() const { return types_; }
    // value of `v` given in unit `from`, expressed in unit `to` (same formula as OPIE)
    static double convert(const ConvType &t, int from, int to, double v);
private:
    std::vector<ConvType> types_;
};
