// calc_engine.h -- Qt-free calculator engine
// Derived from OPIE/Qtopia "calculator" (noncore/tools/calculator/calculatorimpl.cpp)
// Copyright (C) 2000 Trolltech AS. Licensed under GNU GPL version 2.
// Modified for Tamazusa OS: logic separated from the Qt2 UI, Qt types removed.
#pragma once
#include <string>
#include <vector>
#include <functional>

class CalcEngine {
public:
    enum Operation { oNop, oOpenBrace, oCloseBrace, oSum, oPoint, oAdd, oSub, oDiv, oMult,
                     oSin, oCos, oTan, oDivX, oPercent, oXsquared, oRoot, oLog, oLn, oChSign };
    enum State { sStart, sNewNumber, sError };

    CalcEngine();
    void clear();
    void enterDigit(int n);          // 0..9
    void exec(Operation op);         // operators / functions
    void memAdd();                   // M+
    void memRecall();                // MR
    void memClear();                 // MC
    void applyConversion(const std::function<double(double)> &f); // replaces the current number
    double currentNumber() const { return num_; }
    void clearEntry();               // CE (first press: clear number, second: clear all)

    const std::string &display() const { return disp_; }
    bool error() const { return state_ == sError; }
    bool hasMemory() const { return mem_ != 0; }
    int numDigits() const { return 15; }

private:
    struct Op { double number; Operation operation; };
    void processStack(int op);
    double evalExpr(int op);
    void show(double v);

    std::vector<Op> stack_;
    State state_;
    double acc_, num_, mem_;
    int numDecimals_, numOpenBraces_;
    bool flPoint_;
    std::string disp_, fake_;
};
