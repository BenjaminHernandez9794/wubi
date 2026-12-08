// 快捷输入（内部头文件）
#pragma once

#include <string>
#include <vector>

#include "wubi/engine.h"

namespace wubi {

// rq / sj / xq：当前日期、时间、星期
std::vector<Candidate> DateTimeShortcut(const std::string& in);
// zv 引导：zv 列出符号类别；zv+类别码 列出符号；zv+数字 给出中文数字、大写金额、千分位
std::vector<Candidate> ZvCandidates(const std::string& in);
// "1234.5" -> 一千二百三十四点五；upper_money 时 -> 壹仟贰佰叁拾肆元伍角
std::string NumberToChinese(const std::string& digits, bool upper_money);

}  // namespace wubi
