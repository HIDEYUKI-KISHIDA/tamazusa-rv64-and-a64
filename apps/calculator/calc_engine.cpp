// Derived from OPIE/Qtopia calculatorimpl.cpp, Copyright (C) 2000 Trolltech AS, GNU GPL v2.
#include "calc_engine.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

CalcEngine::CalcEngine() : mem_(0) { clear(); }

void CalcEngine::show(double v) {
    char buf[512];
    snprintf(buf, sizeof buf, "%.*g", numDigits() - 2, v);
    disp_ = buf;
}

void CalcEngine::clear() {
    acc_ = num_ = 0; stack_.clear(); state_ = sStart;
    numDecimals_ = 0; numOpenBraces_ = 0; flPoint_ = false;
    fake_.clear(); show(0);
}

void CalcEngine::memAdd() { mem_ += num_; state_ = sNewNumber; }
void CalcEngine::memRecall() { acc_ = num_ = mem_; state_ = sNewNumber; show(mem_); }
void CalcEngine::memClear() { mem_ = 0; }

void CalcEngine::applyConversion(const std::function<double(double)> &f) {
    if (state_ == sError) return;
    num_ = f(num_); acc_ = num_; state_ = sNewNumber; show(num_);
}

void CalcEngine::clearEntry() {
    if (state_ == sStart) {
        state_ = sNewNumber; num_ = acc_ = 0; flPoint_ = false; show(0);
        fake_.clear(); numDecimals_ = 0;
    } else clear();
}

void CalcEngine::enterDigit(int n) {
    if (state_ == sError) return;
    if (state_ == sStart) {
        if (num_ > 0) {
            char b[64]; snprintf(b, sizeof b, "%.*g", numDigits(), num_);
            if ((int)strlen(b) > numDigits() - 2) return;
        } else if ((int)fake_.size() >= numDigits() || numDecimals_ >= 12) return;
    }
    if (state_ == sNewNumber) {
        state_ = sStart; acc_ = 0;
        if (flPoint_) { numDecimals_ = 1; num_ = n / std::pow(10.0, numDecimals_); }
        else num_ = n;
    } else if (flPoint_) {
        numDecimals_++;
        if (num_ < 0) num_ -= n / std::pow(10.0, numDecimals_);
        else          num_ += n / std::pow(10.0, numDecimals_);
    } else {
        num_ *= 10;
        if (num_ < 0) num_ -= n; else num_ += n;
    }
    if (flPoint_) {
        // show trailing zeros while typing, e.g. "0.000" or "1.100"
        char b[64]; snprintf(b, sizeof b, "%.*f", numDecimals_, num_);
        fake_ = b; disp_ = fake_;
    } else show(num_);
}

void CalcEngine::exec(Operation i) {
    if (state_ == sError) return;
    switch (i) {
    case oDivX: case oLog: case oLn: case oSin: case oCos: case oTan:
        num_ = evalExpr(i); break;
    case oAdd: case oSub:
        processStack(oAdd); stack_.push_back({num_, i}); break;
    case oDiv: case oMult: case oRoot: case oXsquared:
        processStack(oDiv); stack_.push_back({num_, i}); break;
    case oChSign: num_ = -num_; show(num_); return;
    case oOpenBrace:
        stack_.push_back({0, oOpenBrace}); numOpenBraces_++; state_ = sNewNumber; return;
    case oCloseBrace:
        if (numOpenBraces_ == 0) return;
        processStack(oAdd);
        if (!stack_.empty()) stack_.pop_back();   // pops the open brace
        state_ = sNewNumber; numOpenBraces_--; break;
    case oPoint: flPoint_ = true; return;
    case oPercent: processStack(oPercent); break;
    case oSum: processStack(oSum); break;
    default: return;
    }
    if (state_ == sError) { disp_ = "Error"; return; }
    show(num_);
    state_ = sNewNumber; numDecimals_ = 0; flPoint_ = false;
}

void CalcEngine::processStack(int op) {
    bool percent = false;
    if (op == oPercent) { percent = true; op = oSum; }
    while (!stack_.empty() && stack_.back().operation >= op) {
        Op o = stack_.back(); stack_.pop_back();
        acc_ = o.number;
        if (percent) {
            if (o.operation == oAdd || o.operation == oSub) num_ = acc_ * num_ / 100;
            else num_ = num_ / 100;
        }
        num_ = evalExpr(o.operation);
        percent = false;
    }
}

double CalcEngine::evalExpr(int op) {
    double sum = 0;
    switch (op) {
    case oPercent: sum = num_ / 100.; break;
    case oDivX: if (num_ == 0) state_ = sError; else sum = 1 / num_; break;
    case oXsquared: sum = std::pow(acc_, num_); break;
    case oSub: sum = acc_ - num_; break;
    case oMult: sum = acc_ * num_; break;
    case oAdd: sum = acc_ + num_; break;
    case oDiv: if (num_ == 0) state_ = sError; else sum = acc_ / num_; break;
    case oRoot:
        if (acc_ < 0 && (int)num_ == num_ && ((int)num_) % 2 == 1) sum = -std::pow(-acc_, 1 / num_);
        else sum = std::pow(acc_, 1 / num_);
        break;
    case oLog: sum = std::log10(num_); break;
    case oLn:  sum = std::log(num_); break;
    case oTan: sum = std::tan(num_); break;
    case oSin: sum = std::sin(num_); break;
    case oCos: sum = std::cos(num_); break;
    default: sum = num_; break;
    }
    if (std::isinf(sum) || std::isnan(sum)) state_ = sError;
    return sum;
}
