// Derived from OPIE/Qtopia calculatorimpl.cpp, Copyright (C) 2000 Trolltech AS, GNU GPL v2.
#include "unit_converter.h"
#include <sstream>
#include <cstdlib>

static std::string rstrip(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

bool UnitConverter::parse(const std::string &text) {
    types_.clear();
    std::istringstream in(text);
    std::string line;
    ConvType cur; int n = 0; bool open = false;
    while (std::getline(in, line)) {
        line = rstrip(line);
        if (line.compare(0, 9, "STARTTYPE") == 0) {
            cur = ConvType(); n = 0; open = true;
            cur.name = line.size() > 10 ? line.substr(10) : "";
            for (int i = 0; i < kButtons; i++) cur.ratio[i] = 1, cur.pre[i] = cur.post[i] = 0;
        } else if (open && line.compare(0, 4, "NAME") == 0 && n < kButtons) {
            cur.unit[n] = line.size() > 5 ? line.substr(5) : "";
            std::string r, p, q;
            std::getline(in, r); std::getline(in, p); std::getline(in, q);
            cur.ratio[n] = std::atof(rstrip(r).substr(6).c_str());
            cur.pre[n]   = std::atof(rstrip(p).substr(7).c_str());
            cur.post[n]  = std::atof(rstrip(q).substr(8).c_str());
            n++;
        } else if (open && line.find("ENDTYPE") != std::string::npos) {
            types_.push_back(cur); open = false;
        }
    }
    return !types_.empty();
}

double UnitConverter::convert(const ConvType &t, int from, int to, double v) {
    return (v + t.pre[from]) / t.ratio[from] * t.ratio[to] + t.post[to];
}
