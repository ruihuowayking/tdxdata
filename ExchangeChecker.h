#pragma once
#include <string>
#include <cctype>
#include <unordered_set>

// 扩展枚举：覆盖股票+期货所有交易所（强类型，避免魔数）
enum class ExchangeType {
    // 股票交易所
    SSE,    // 上交所
    SZSE,   // 深交所
    BSE,    // 北交所
    // 期货交易所
    SHFE,   // 上期所
    DCE,    // 大商所
    CZCE,   // 郑商所
    CFFEX,  // 中金所
    GFEX,   // 广期所
    UNKNOWN // 未知
};

/**
 * @brief 工具函数：提取期货代码的纯字母部分（忽略数字/符号），并转为大写
 * @param code 原始期货代码（如MA2605、ma、IC2609）
 * @return 纯大写字母代码（如MA、IC）
 */
inline std::string extractFuturesCode(const std::string& code) {
    std::string pureCode;
    for (char c : code) {
        if (std::isalpha(c)) { // 只保留字母
            pureCode += static_cast<char>(std::toupper(c)); // 转大写（避免符号转换问题）
        } else {
            break; // 遇到非字母（数字/符号）停止，合约月份在字母后
        }
    }
    return pureCode;
}

/**
 * @brief 核心函数：输入代码（股票/期货），返回所属交易所枚举
 * @param code 股票代码（6位数字）/期货代码（字母开头，可带月份）
 * @return 交易所枚举类型（ExchangeType）
 */
inline ExchangeType getExchange(const std::string& code) {
    // ========== 第一步：判断是否为股票代码（6位纯数字） ==========
    bool isStockCode = true;
    if (code.size() == 6) {
        for (char c : code) {
            if (!std::isdigit(c)) {
                isStockCode = false;
                break;
            }
        }
    } else {
        isStockCode = false;
    }

    // 股票代码匹配逻辑（2026最新规则：北交所83/87/88/899/920）
    if (isStockCode) {
        const std::string prefix2 = code.substr(0, 2);
        const std::string prefix3 = code.substr(0, 3);

        // 北交所规则
        if (prefix2 == "83" || prefix2 == "87" || prefix2 == "88" || 
            prefix3 == "899" || prefix3 == "920") {
            return ExchangeType::BSE;
        }
        // 上交所规则（60=主板，68=科创板，90=B股）
        if (prefix2 == "60" || prefix2 == "68" || prefix2 == "90") {
            return ExchangeType::SSE;
        }
        // 深交所规则（00=主板，30=创业板，20=B股）
        if (prefix2 == "00" || prefix2 == "30" || prefix2 == "20") {
            return ExchangeType::SZSE;
        }
        return ExchangeType::UNKNOWN;
    }

    // ========== 第二步：判断是否为期货代码（字母开头） ==========
    const std::string pureFuturesCode = extractFuturesCode(code);
    if (pureFuturesCode.empty()) {
        return ExchangeType::UNKNOWN;
    }

    // 2026最新期货品种代码集合（各交易所）
    static const std::unordered_set<std::string> SHFE_CODES = {
        "CU", "AL", "ZN", "PB", "NI", "SN", "AU", "AG", "RB", "HC", "SS", "SC", "FU", "BU", "RU"
    };
    static const std::unordered_set<std::string> DCE_CODES = {
        "C", "CS", "A", "B", "M", "Y", "P", "JD", "EG", "EB", "L", "PP", "V", "J", "JM", "I"
    };
    static const std::unordered_set<std::string> CZCE_CODES = {
        "MA", "TA", "CF", "SR", "OI", "RM", "ZC", "FG", "SA", "UR", "AP", "CJ", "PK"
    };
    static const std::unordered_set<std::string> CFFEX_CODES = {
        "IF", "IC", "IH", "IM", "IO", "TF", "T", "TS", "TL"
    };
    static const std::unordered_set<std::string> GFEX_CODES = {
        "SI", "LC", "RE", "NR"
    };

    // 匹配期货交易所
    if (SHFE_CODES.count(pureFuturesCode)) {
        return ExchangeType::SHFE;
    } else if (DCE_CODES.count(pureFuturesCode)) {
        return ExchangeType::DCE;
    } else if (CZCE_CODES.count(pureFuturesCode)) {
        return ExchangeType::CZCE;
    } else if (CFFEX_CODES.count(pureFuturesCode)) {
        return ExchangeType::CFFEX;
    }else if (GFEX_CODES.count(pureFuturesCode)) {
        return ExchangeType::GFEX;
    }

    // 无匹配规则
    return ExchangeType::UNKNOWN;
}

/**
 * @brief 辅助函数：交易所枚举转中文名称（易读展示）
 * @param type 交易所枚举类型
 * @return 中文名称（如"上交所（股票）"）
 */
inline std::string exchangeToChinese(ExchangeType type) {
    switch (type) {
        case ExchangeType::SSE:    return "上交所（股票）";
        case ExchangeType::SZSE:   return "深交所（股票）";
        case ExchangeType::BSE:    return "北交所（股票）";
        case ExchangeType::SHFE:   return "上期所（期货）";
        case ExchangeType::DCE:    return "大商所（期货）";
        case ExchangeType::CZCE:   return "郑商所（期货）";
        case ExchangeType::CFFEX:  return "中金所（期货）";
        case ExchangeType::GFEX:   return "广期所（期货）";

        default:                   return "未知交易所";
    }
}

/**
 * @brief 辅助函数：交易所枚举转英文简称（标准化传输）
 * @param type 交易所枚举类型
 * @return 英文简称（如"SSE"）
 */
inline std::string exchangeToShortName(ExchangeType type) {
    switch (type) {
        case ExchangeType::SSE:    return "SSE";
        case ExchangeType::SZSE:   return "SZSE";
        case ExchangeType::BSE:    return "BSE";
        case ExchangeType::SHFE:   return "SHFE";
        case ExchangeType::DCE:    return "DCE";
        case ExchangeType::CZCE:   return "CZCE";
        case ExchangeType::CFFEX:  return "CFFEX";
        default:                   return "UNKNOWN";
    }
}