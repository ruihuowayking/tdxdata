// 标准库头文件
#include <iostream>      // 标准输入输出流
#include <fstream>       // 文件流操作
#include <vector>        // 动态数组容器
#include <string>        // 字符串类
#include <cstdint>       // 固定宽度整数类型
#include <iomanip>       // 输入输出格式控制
#include <sstream>       // 字符串流
#include <algorithm>     // 算法库（sort, transform等）
#include <cstdlib>        // 环境变量访问（getenv）
#include <map>            // 映射容器（用于HTTP参数解析）
#include "ExchangeChecker.h"  // 交易所识别模块

// 文件系统操作（C++17特性，需要条件编译）
#if __cplusplus >= 201703L || (defined(_MSC_VER) && _MSC_VER >= 1914)
    // C++17或MSVC 2017+：使用标准filesystem库
    #include <filesystem>
    namespace fs = std::filesystem;
    #define USE_FILESYSTEM 1
#elif defined(__GNUC__) && __GNUC__ >= 8 && __cplusplus >= 201703L
    // GCC 8+ 且 C++17：使用标准filesystem库
    #include <filesystem>
    namespace fs = std::filesystem;
    #define USE_FILESYSTEM 1
#else
    // C++11兼容：使用传统文件检查方法
    #define USE_FILESYSTEM 0
    #ifndef _WIN32
        #include <sys/stat.h>  // Linux/Unix: stat函数
        #include <unistd.h>     // Linux/Unix: 环境变量等
    #endif
#endif

// Windows平台特定头文件（用于设置控制台编码和网络）
#ifdef _WIN32
// winsock2.h必须在windows.h之前包含
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
// 注意：ws2_32库通过链接器参数 -lws2_32 链接（在CMakeLists.txt和Makefile中配置）
// MSVC编译器可以使用: #pragma comment(lib, "ws2_32.lib")
// 但MinGW/GCC不支持此pragma，需要通过链接器参数链接
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#endif

/**
 * @brief 通达信日线数据结构（每条记录32字节）
 * 
 * 通达信日线数据文件格式说明：
 * - 每条记录固定32字节
 * - 价格字段存储为整数，实际价格 = 值 / 100
 * - 数据按日期倒序存储（最新日期在前）
 */
struct DayLineData {
    uint32_t date;      // 日期，格式：YYYYMMDD
    int32_t open;       // 开盘价 * 100（实际价格需除以100）
    int32_t high;       // 最高价 * 100
    int32_t low;        // 最低价 * 100
    int32_t close;      // 收盘价 * 100
    float amount;       // 成交额（单位：元）
    int32_t volume;     // 成交量（单位：手）
    int32_t reserved;   // 保留字段
};

/**
 * @brief 通达信期货日线数据结构（每条记录32字节）
 * 
 * 期货数据结构与股票不同：
 * - 价格字段（open/high/low/close）是float类型，直接存储实际价格
 * - 没有成交额（amount），而是有持仓量（open_interest）和结算价（settlement_price）
 * - 数据按日期倒序存储（最新日期在前）
 */
struct FuturesDayLineData {
    uint32_t date;              // 日期，格式：YYYYMMDD
    float open;                 // 开盘价（直接是浮点数，不需要除以100）
    float high;                 // 最高价
    float low;                  // 最低价
    float close;                // 收盘价
    int32_t open_interest;      // 持仓量（单位：手）
    int32_t volume;             // 成交量（单位：手）
    float settlement_price;     // 结算价
};

/**
 * @brief 通达信分钟线数据结构（每条记录32字节）
 * 
 * 数据格式说明：
 * - 没有文件头，直接从文件开始读取
 * - 每条记录固定32字节
 * - 字段顺序：date(2字节无符号short), time(2字节short), open(4字节float), high(4字节float), 
 *            low(4字节float), close(4字节float), amount(4字节float), volume(4字节int)
 * - 日期是2字节压缩格式（无符号整数），需要解压缩
 * - 时间是2字节有符号整数，表示从0点开始的分钟数
 * - 价格字段是float类型，直接存储实际价格
 * - 成交额是float类型，直接存储实际成交额
 * - 成交量是int类型，需要除以100.0
 */
struct MinuteLineData {
    uint16_t compressed_date;  // 日期压缩格式（2字节，无符号整数）
    int16_t time_minutes;    // 时间（从0点开始的分钟数，2字节）
    float open;              // 开盘价（直接是浮点数）
    float high;              // 最高价
    float low;               // 最低价
    float close;             // 收盘价
    float amount;            // 成交额（直接是浮点数，单位：元）
    int32_t volume;          // 成交量（int类型，直接使用）
    
    // 解压缩后的日期和时间（用于筛选和排序）
    uint32_t date;           // 解压缩后的日期（YYYYMMDD格式）
    uint32_t time;           // 格式化后的时间（HHMMSS格式）
};

/**
 * @brief 通达信期货分钟线数据结构（32字节每条记录）
 * 
 * 期货分钟线数据格式：
 * - 每条记录固定32字节
 * - 字段顺序：date(2字节无符号short), time(2字节short), open(4字节float), high(4字节float),
 *            low(4字节float), close(4字节float), open_interest(4字节int), volume(4字节int), reserved(4字节int)
 * - 日期是2字节压缩格式（无符号整数），需要解压缩
 * - 时间是2字节有符号整数，表示从0点开始的分钟数
 * - 价格字段是float类型，直接存储实际价格
 * - 持仓量是int类型
 * - 成交量是int类型，直接使用，不需要除以100
 */
struct FuturesMinuteLineData {
    uint16_t compressed_date;  // 日期压缩格式（2字节，无符号整数）
    int16_t time_minutes;     // 时间（从0点开始的分钟数，2字节）
    float open;               // 开盘价（直接是浮点数）
    float high;               // 最高价
    float low;                // 最低价
    float close;              // 收盘价
    int32_t open_interest;    // 持仓量（int类型）
    int32_t volume;           // 成交量（int类型，直接使用）
    int32_t reserved;         // 保留字段
    
    // 解压缩后的日期和时间（用于筛选和排序）
    uint32_t date;            // 解压缩后的日期（YYYYMMDD格式）
    uint32_t time;             // 格式化后的时间（HHMMSS格式）
};

/**
 * @brief 将交易所类型转换为通达信目录格式
 * 
 * 通达信数据存储目录结构：
 * - 股票：vipdoc/{market}/lday/ 或 vipdoc/{market}/fzline/
 * - 期货：vipdoc/ds/lday/ 或 vipdoc/ds/fzline/
 * 
 * @param exchange 交易所类型枚举
 * @return 通达信市场目录名（sh/sz/bj/ds）
 */
inline std::string exchangeToTdxMarket(ExchangeType exchange) {
    switch (exchange) {
        case ExchangeType::SSE:    return "sh";  // 上交所 -> sh目录
        case ExchangeType::SZSE:    return "sz";  // 深交所 -> sz目录
        case ExchangeType::BSE:     return "bj";  // 北交所 -> bj目录
        case ExchangeType::SHFE:    // 上期所（期货）
        case ExchangeType::DCE:     // 大商所（期货）
        case ExchangeType::CZCE:    // 郑商所（期货）
        case ExchangeType::CFFEX:   // 中金所（期货）
        case ExchangeType::GFEX:    // 广期所（期货）
            return "ds";  // 所有期货交易所统一使用ds目录
        default:
            return "sh";  // 默认上海
    }
}

/**
 * @brief 根据交易所获取期货文件名的市场代码前缀
 * 
 * 通达信期货文件命名规则：
 * - 文件名格式：{市场代码前缀}#{期货代码}.day
 * - 例如：28#M2605.day（郑商所豆粕）
 * 
 * @param exchange 交易所类型枚举
 * @return 市场代码前缀（如"28#", "29#"等），股票返回空字符串
 */
inline std::string exchangeToTdxMarketPrefix(ExchangeType exchange) {
    switch (exchange) {
        case ExchangeType::SHFE:    return "30#";  // 上期所（期货）
        case ExchangeType::DCE:     return "29#";   // 大商所（期货）
        case ExchangeType::CZCE:    return "28#";   // 郑商所（期货）
        case ExchangeType::CFFEX:   return "47#";  // 中金所（期货）
        case ExchangeType::GFEX:    return "66#";  // 广期所（期货）
        default:
            return "";  // 股票没有前缀
    }
}

/**
 * @brief 通达信数据读取器类
 * 
 * 负责从通达信数据文件中读取日线和分钟线数据
 */
class TdxDataReader {
public:
    /**
     * @brief 读取日线数据
     * 
     * @param filepath 数据文件路径
     * @param startDate 开始日期（YYYYMMDD格式）
     * @param endDate 结束日期（YYYYMMDD格式）
     * @param data 输出参数，存储读取的数据
     * @return true 读取成功，false 读取失败
     */
    static bool readDayData(const std::string& filepath, 
                           uint32_t startDate, 
                           uint32_t endDate,
                           std::vector<DayLineData>& data) {
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open()) {
            return false;
        }

        // 获取文件大小
        file.seekg(0, std::ios::end);
        size_t fileSize = file.tellg();
        file.seekg(0, std::ios::beg);

        // 计算记录数
        size_t recordCount = fileSize / sizeof(DayLineData);
        
        data.clear();
        data.reserve(recordCount);

        DayLineData record;
        while (file.read(reinterpret_cast<char*>(&record), sizeof(DayLineData))) {
            // 检查日期范围
            if (record.date >= startDate && record.date <= endDate) {
                data.push_back(record);
            }
        }

        file.close();
        
        // 按日期排序（通达信数据通常是倒序的）
        std::sort(data.begin(), data.end(), 
                  [](const DayLineData& a, const DayLineData& b) {
                      return a.date < b.date;
                  });

        return true;
    }

    /**
     * @brief 读取期货日线数据
     * 
     * 期货数据结构与股票不同，价格字段是float类型
     * 
     * @param filepath 数据文件路径
     * @param startDate 开始日期（YYYYMMDD格式）
     * @param endDate 结束日期（YYYYMMDD格式）
     * @param data 输出参数，存储读取的数据
     * @return true 读取成功，false 读取失败
     */
    static bool readFuturesDayData(const std::string& filepath, 
                                   uint32_t startDate, 
                                   uint32_t endDate,
                                   std::vector<FuturesDayLineData>& data) {
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open()) {
            return false;
        }

        // 获取文件大小
        file.seekg(0, std::ios::end);
        size_t fileSize = file.tellg();
        file.seekg(0, std::ios::beg);

        // 计算记录数
        size_t recordCount = fileSize / sizeof(FuturesDayLineData);
        
        data.clear();
        data.reserve(recordCount);

        FuturesDayLineData record;
        while (file.read(reinterpret_cast<char*>(&record), sizeof(FuturesDayLineData))) {
            // 检查日期范围
            if (record.date >= startDate && record.date <= endDate) {
                data.push_back(record);
            }
        }

        file.close();
        
        // 按日期排序（通达信数据通常是倒序的）
        std::sort(data.begin(), data.end(), 
                  [](const FuturesDayLineData& a, const FuturesDayLineData& b) {
                      return a.date < b.date;
                  });

        return true;
    }

    /**
     * @brief 判断文件路径是否为期货数据文件
     * 
     * @param filepath 文件路径
     * @return true 是期货文件，false 是股票文件
     */
    static bool isFuturesFile(const std::string& filepath) {
        return (filepath.find("/ds/lday/") != std::string::npos ||
                filepath.find("\\ds\\lday\\") != std::string::npos ||
                filepath.find("/ds/minline/") != std::string::npos ||
                filepath.find("\\ds\\minline\\") != std::string::npos ||
                filepath.find("#") != std::string::npos);
    }

    /**
     * @brief 解压缩2字节日期格式为YYYYMMDD
     * 
     * 通达信日期压缩格式说明：
     * - 日期压缩为2字节无符号整数（uint16_t）
     * - 年份偏移量：compressedDate / 2048，基准年份为2004
     * - 月份：compressedDate % 2048 / 100
     * - 日期：compressedDate % 2048 % 100
     * 
     * @param compressedDate 2字节压缩日期（无符号整数）
     * @return YYYYMMDD格式的日期，转换失败返回0
     */
    static uint32_t decompressDate(uint16_t compressedDate) {
        // 基准年份
        const uint32_t baseYear = 2004;
        
        // 计算年份：年份偏移量 + 基准年份
        uint32_t year = (compressedDate / 2048) + baseYear;
        
        // 计算月份和日期
        uint32_t remainder = compressedDate % 2048;
        uint32_t month = remainder / 100;
        uint32_t day = remainder % 100;
        
        // 验证结果合理性
        if (year >= 2000 && year <= 2100 && month >= 1 && month <= 12 && day >= 1 && day <= 31) {
            return year * 10000 + month * 100 + day;
        }
        
        return 0;  // 转换失败
    }

    /**
     * @brief 读取股票分钟线数据（LC1/LC5文件）
     * 
     * 数据格式说明：
     * - 没有文件头，直接从文件开始读取
     * - 每条记录32字节：date(2字节无符号short), time(2字节short), open(4字节float), 
     *            high(4字节float), low(4字节float), close(4字节float), amount(4字节float), volume(4字节int)
     * - 日期是2字节压缩格式（无符号整数），需要解压缩
     * - 时间是2字节有符号整数（从0点开始的分钟数）
     * - 价格和成交额是float类型
     * - 成交量是int类型，需要除以100.0
     * 
     * @param filepath 数据文件路径
     * @param startDate 开始日期（YYYYMMDD格式，用于筛选）
     * @param endDate 结束日期（YYYYMMDD格式，用于筛选）
     * @param data 输出参数，存储读取的数据
     * @return true 读取成功，false 读取失败
     */
    static bool readMinuteData(const std::string& filepath,
                              uint32_t startDate,
                              uint32_t endDate,
                              std::vector<MinuteLineData>& data) {
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open()) {
            return false;
        }

        // 获取文件大小（没有文件头，直接从文件开始读取）
        file.seekg(0, std::ios::end);
        size_t fileSize = file.tellg();
        file.seekg(0, std::ios::beg);

        // 计算记录数
        size_t recordCount = fileSize / 32;
        
        data.clear();
        data.reserve(recordCount);

        // 使用缓冲区读取，逐字节解析（避免结构体对齐问题）
        char buffer[32];
        size_t totalRead = 0;
        size_t validRecords = 0;
        
        while (file.read(buffer, 32)) {
            totalRead++;
            MinuteLineData record;
            
            // 解析字段（小端序）
            record.compressed_date = *reinterpret_cast<uint16_t*>(&buffer[0]);   // 2字节无符号short
            record.time_minutes = *reinterpret_cast<int16_t*>(&buffer[2]);       // 2字节short
            record.open = *reinterpret_cast<float*>(&buffer[4]);                 // 4字节float
            record.high = *reinterpret_cast<float*>(&buffer[8]);                 // 4字节float
            record.low = *reinterpret_cast<float*>(&buffer[12]);                 // 4字节float
            record.close = *reinterpret_cast<float*>(&buffer[16]);              // 4字节float
            record.amount = *reinterpret_cast<float*>(&buffer[20]);               // 4字节float
            record.volume = *reinterpret_cast<int32_t*>(&buffer[24]);     // 4字节int
            
            // 解压缩日期
            record.date = decompressDate(record.compressed_date);
            
            // 转换时间：分钟数 -> HHMMSS格式（需要减去1分钟）
            int totalMinutes = static_cast<int>(record.time_minutes);
            if (totalMinutes > 0) {
                totalMinutes = totalMinutes - 1;  // 减去1分钟
            }
            int hour = totalMinutes / 60;
            int minute = totalMinutes % 60;
            record.time = hour * 10000 + minute * 100;  // HHMMSS格式（秒为00）
            
            // 检查日期范围（使用解压缩后的日期）
            if (record.date > 0 && record.date >= startDate && record.date <= endDate) {
                // 过滤空记录（无交易的分钟线）
                if (record.volume > 0 || record.open > 0) {
                    data.push_back(record);
                    validRecords++;
                }
            }
        }

        // 检查读取是否异常（非EOF导致的读取失败）
        if (!file.eof() && file.fail()) {
            file.close();
            return false;
        }

        file.close();
        
        // 按日期和时间排序
        std::sort(data.begin(), data.end(),
                  [](const MinuteLineData& a, const MinuteLineData& b) {
                      if (a.date != b.date) {
                          return a.date < b.date;
                      }
                      return a.time < b.time;
                  });

        return true;
    }

    /**
     * @brief 读取期货分钟线数据（LC1/LC5文件）
     * 
     * 数据格式说明：
     * - 没有文件头，直接从文件开始读取
     * - 每条记录32字节：date(2字节无符号short), time(2字节short), open(4字节float), 
     *            high(4字节float), low(4字节float), close(4字节float), 
     *            open_interest(4字节int), volume(4字节int), reserved(4字节int)
     * - 日期是2字节压缩格式（无符号整数），需要解压缩
     * - 时间是2字节有符号整数（从0点开始的分钟数）
     * - 价格是float类型
     * - 持仓量和成交量是int类型，成交量直接使用，不需要除以100
     * 
     * @param filepath 数据文件路径
     * @param startDate 开始日期（YYYYMMDD格式，用于筛选）
     * @param endDate 结束日期（YYYYMMDD格式，用于筛选）
     * @param data 输出参数，存储读取的数据
     * @return true 读取成功，false 读取失败
     */
    static bool readFuturesMinuteData(const std::string& filepath,
                                      uint32_t startDate,
                                      uint32_t endDate,
                                      std::vector<FuturesMinuteLineData>& data) {
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open()) {
            return false;
        }

        // 获取文件大小（没有文件头，直接从文件开始读取）
        file.seekg(0, std::ios::end);
        size_t fileSize = file.tellg();
        file.seekg(0, std::ios::beg);

        // 计算记录数
        size_t recordCount = fileSize / 32;
        
        data.clear();
        data.reserve(recordCount);

        // 使用缓冲区读取，逐字节解析（避免结构体对齐问题）
        char buffer[32];
        size_t totalRead = 0;
        size_t validRecords = 0;
        
        while (file.read(buffer, 32)) {
            totalRead++;
            FuturesMinuteLineData record;
            
            // 解析字段（小端序）
            record.compressed_date = *reinterpret_cast<uint16_t*>(&buffer[0]);   // 2字节无符号short
            record.time_minutes = *reinterpret_cast<int16_t*>(&buffer[2]);       // 2字节short
            record.open = *reinterpret_cast<float*>(&buffer[4]);                 // 4字节float
            record.high = *reinterpret_cast<float*>(&buffer[8]);                 // 4字节float
            record.low = *reinterpret_cast<float*>(&buffer[12]);                 // 4字节float
            record.close = *reinterpret_cast<float*>(&buffer[16]);               // 4字节float
            record.open_interest = *reinterpret_cast<int32_t*>(&buffer[20]);      // 4字节int
            record.volume = *reinterpret_cast<int32_t*>(&buffer[24]);            // 4字节int
            record.reserved = *reinterpret_cast<int32_t*>(&buffer[28]);         // 4字节int
            
            // 解压缩日期
            record.date = decompressDate(record.compressed_date);
            
            // 转换时间：分钟数 -> HHMMSS格式（需要减去1分钟）
            int totalMinutes = static_cast<int>(record.time_minutes);
            if (totalMinutes > 0) {
                totalMinutes = totalMinutes - 1;  // 减去1分钟
            }
            int hour = totalMinutes / 60;
            int minute = totalMinutes % 60;
            record.time = hour * 10000 + minute * 100;  // HHMMSS格式（秒为00）
            
            // 检查日期范围（使用解压缩后的日期）
            if (record.date > 0 && record.date >= startDate && record.date <= endDate) {
                // 过滤空记录（无交易的分钟线）
                if (record.volume > 0 || record.open > 0) {
                    data.push_back(record);
                    validRecords++;
                }
            }
        }

        // 检查读取是否异常（非EOF导致的读取失败）
        if (!file.eof() && file.fail()) {
            file.close();
            return false;
        }

        file.close();
        
        // 按日期和时间排序
        std::sort(data.begin(), data.end(),
                  [](const FuturesMinuteLineData& a, const FuturesMinuteLineData& b) {
                      if (a.date != b.date) {
                          return a.date < b.date;
                      }
                      return a.time < b.time;
                  });

        return true;
    }

    /**
     * @brief 查找数据文件路径
     * 
     * 根据股票/期货代码和数据类型，构建通达信数据文件的完整路径
     * 
     * @param code 股票或期货代码（如：600000, sh000001, m2605）
     * @param dataType 数据类型：day(日线), lc1(1分钟), lc5(5分钟)
     * @param tdxPath 通达信安装路径（空字符串则自动查找）
     * @return 数据文件的完整路径，失败返回空字符串
     */
    static std::string findDataFile(const std::string& code, 
                                    const std::string& dataType,
                                    const std::string& tdxPath = "") {
        // 获取通达信安装路径
        std::string basePath = tdxPath.empty() ? getDefaultTdxPath() : tdxPath;
        
        // 使用 ExchangeChecker 识别交易所类型
        ExchangeType exchange = getExchange(code);
        
        // 转换为通达信目录格式（sh/sz/bj/ds）
        std::string market = exchangeToTdxMarket(exchange);
        // 获取期货文件名的市场代码前缀（如"28#", "29#"等）
        std::string marketPrefix = exchangeToTdxMarketPrefix(exchange);
        
        // 判断是否为期货交易所
        bool isFutures = (exchange == ExchangeType::SHFE || 
                         exchange == ExchangeType::DCE  || 
                         exchange == ExchangeType::GFEX || 
                         exchange == ExchangeType::CZCE || 
                         exchange == ExchangeType::CFFEX);
        
        std::string filename;
        
        if (isFutures) {
            // 期货：文件名格式为 {市场代码前缀}#{期货代码}
            // 例如：28#M2605.day（郑商所豆粕）
            filename = marketPrefix + code;
            std::transform(filename.begin(), filename.end(), filename.begin(), ::toupper);
        } else {
            // 股票：处理文件名格式
            if (code.length() >= 2) {
                std::string prefix = code.substr(0, 2);
                std::transform(prefix.begin(), prefix.end(), prefix.begin(), ::tolower);
                
                // 如果代码已包含市场前缀（如sh000001），直接使用
                if (prefix == "sh" || prefix == "sz" || prefix == "bj") {
                    market = prefix;  // 更新market为代码中的前缀
                    filename = code;
                    std::transform(filename.begin(), filename.end(), filename.begin(), ::tolower);
                } else {
                    // 纯数字代码（如600000），需要添加市场前缀
                    filename = market + code;
                    std::transform(filename.begin(), filename.end(), filename.begin(), ::tolower);
                }
            } else {
                // 代码长度不足，默认添加市场前缀
                filename = market + code;
                std::transform(filename.begin(), filename.end(), filename.begin(), ::tolower);
            }
        }
        
        // 调试输出：显示识别结果
        std::cout << "market: " << market << " filename: " << filename << "\n";
        
        // 根据数据类型构建文件路径
        std::string filepath;
        if (dataType == "day") {
            // 日线数据：vipdoc/{market}/lday/{filename}.day
            filepath = basePath + "/vipdoc/" + market + "/lday/" + filename + ".day";
        } else if (dataType == "lc1") {
            // 1分钟线数据：vipdoc/{market}/minline/{filename}.lc1
            filepath = basePath + "/vipdoc/" + market + "/minline/" + filename + ".lc1";
        } else if (dataType == "lc5") {
            // 5分钟线数据：vipdoc/{market}/minline/{filename}.lc5
            filepath = basePath + "/vipdoc/" + market + "/minline/" + filename + ".lc5";
        } else {
            return ""; // 未知数据类型
        }
        
        return filepath;
    }

private:
    /**
     * @brief 检查文件或目录是否存在（跨平台兼容）
     * 
     * @param path 文件或目录路径
     * @return true 存在，false 不存在
     */
    static bool pathExists(const std::string& path) {
        #if USE_FILESYSTEM
            // C++17或GCC 8+：使用filesystem库
            return fs::exists(path);
        #else
            // C++11兼容：使用传统方法
            #ifdef _WIN32
                // Windows: 使用文件流检查
                std::ifstream file(path.c_str());
                bool exists = file.good();
                file.close();
                return exists;
            #else
                // Linux/Unix: 使用stat函数
                struct stat info;
                return (stat(path.c_str(), &info) == 0);
            #endif
        #endif
    }

    /**
     * @brief 展开用户主目录路径（将~替换为实际路径）
     * 
     * @param path 可能包含~的路径
     * @return 展开后的路径
     */
    static std::string expandHomePath(const std::string& path) {
        if (path.empty() || path[0] != '~') {
            return path;
        }
        
        #ifdef _WIN32
            // Windows: 使用USERPROFILE环境变量
            const char* home = std::getenv("USERPROFILE");
            if (!home) {
                home = std::getenv("HOME");
            }
        #else
            // Linux/Unix: 使用HOME环境变量
            const char* home = std::getenv("HOME");
        #endif
        
        if (home) {
            if (path.length() == 1) {
                return std::string(home);
            } else if (path[1] == '/') {
                return std::string(home) + path.substr(1);
            }
        }
        
        return path;  // 无法展开，返回原路径
    }

    /**
     * @brief 获取默认通达信安装路径
     * 
     * 自动查找常见安装位置的通达信目录
     * 
     * @return 通达信安装路径，未找到返回当前目录"."
     */
    static std::string getDefaultTdxPath() {
        std::vector<std::string> possiblePaths;
        
        #ifdef _WIN32
            // Windows默认路径
            possiblePaths = {
                "C:/new_tdx",
                "D:/new_tdx",
                "E:/new_tdx",
                "C:/tdx",
                "D:/tdx",
                "E:/tdx"
            };
        #else
            // Linux/Unix默认路径
            possiblePaths = {
                "/opt/tdx",
                "/usr/local/tdx",
                "~/tdx",
                "~/.tdx",
                "/home/$USER/tdx"
            };
        #endif

        for (const auto& path : possiblePaths) {
            // 展开~路径
            std::string expandedPath = expandHomePath(path);
            std::string vipdocPath = expandedPath + "/vipdoc";
            
            if (pathExists(vipdocPath)) {
                return expandedPath;
            }
        }

        return ".";  // 返回当前目录
    }
};

/**
 * @brief CSV导出器类
 * 
 * 负责将读取的数据导出为CSV格式文件
 */
class CsvExporter {
public:
    /**
     * @brief 导出日线数据到CSV文件
     * 
     * @param data 日线数据向量
     * @param outputFile 输出CSV文件路径
     * @return true 导出成功，false 导出失败
     */
    static bool exportDayData(const std::vector<DayLineData>& data, 
                             const std::string& outputFile) {
        std::ofstream csv(outputFile);
        if (!csv.is_open()) {
            return false;
        }

        // 写入CSV头部
        csv << "Date,Open,High,Low,Close,Amount,Volume\n";

        // 写入数据
        for (const auto& record : data) {
            csv << formatDate(record.date) << ","
                << std::fixed << std::setprecision(3) 
                << (record.open / 100.0) << ","
                << (record.high / 100.0) << ","
                << (record.low / 100.0) << ","
                << (record.close / 100.0) << ","
                << std::setprecision(2) << record.amount << ","
                << record.volume << "\n";
        }

        csv.close();
        return true;
    }

    /**
     * @brief 导出期货日线数据到CSV文件
     * 
     * CSV格式：Date,Open,High,Low,Close,Open_interest,Volume,settlement_price
     * 
     * @param data 期货日线数据向量
     * @param outputFile 输出CSV文件路径
     * @return true 导出成功，false 导出失败
     */
    static bool exportFuturesDayData(const std::vector<FuturesDayLineData>& data, 
                                     const std::string& outputFile) {
        std::ofstream csv(outputFile);
        if (!csv.is_open()) {
            return false;
        }

        // 写入CSV头部
        csv << "Date,Open,High,Low,Close,Open_interest,Volume,settlement_price\n";

        // 写入数据
        for (const auto& record : data) {
            csv << formatDate(record.date) << ","
                << std::fixed << std::setprecision(1)  // 期货价格通常保留1位小数
                << record.open << ","
                << record.high << ","
                << record.low << ","
                << record.close << ","
                << record.open_interest << ","
                << record.volume << ","
                << std::setprecision(1)
                << record.settlement_price << "\n";
        }

        csv.close();
        return true;
    }

    /**
     * @brief 导出股票分钟线数据到CSV文件
     * 
     * CSV格式：date,time,open,high,low,close,amount,vol
     * 
     * @param data 分钟线数据向量
     * @param outputFile 输出CSV文件路径
     * @return true 导出成功，false 导出失败
     */
    static bool exportMinuteData(const std::vector<MinuteLineData>& data,
                                 const std::string& outputFile) {
        std::ofstream csv(outputFile);
        if (!csv.is_open()) {
            return false;
        }

        // 写入CSV头部
        csv << "date,time,open,high,low,close,amount,vol\n";

        // 写入数据
        for (const auto& record : data) {
            // 格式化日期：YYYY-MM-DD
            std::string dateStr = formatDate(record.date);
            
            // 格式化时间：HH:MM:SS
            int hour = record.time / 10000;
            int minute = (record.time / 100) % 100;
            int second = record.time % 100;
            
            std::ostringstream timeOss;
            timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                    << std::setfill('0') << std::setw(2) << minute << ":"
                    << std::setfill('0') << std::setw(2) << second;
            
            csv << dateStr << ","
                << timeOss.str() << ","
                << std::fixed << std::setprecision(2)  // 价格保留2位小数
                << record.open << ","
                << record.high << ","
                << record.low << ","
                << record.close << ","
                << std::setprecision(2)
                << record.amount << ","
                << std::setprecision(2)
                << (record.volume / 100.0) << "\n";  // 成交量除以100.0
        }

        csv.close();
        return true;
    }

    /**
     * @brief 导出期货分钟线数据到CSV文件
     * 
     * CSV格式：date,time,open,high,low,close,volume,open_interest
     * 
     * @param data 期货分钟线数据向量
     * @param outputFile 输出CSV文件路径
     * @return true 导出成功，false 导出失败
     */
    static bool exportFuturesMinuteData(const std::vector<FuturesMinuteLineData>& data,
                                        const std::string& outputFile) {
        std::ofstream csv(outputFile);
        if (!csv.is_open()) {
            return false;
        }

        // 写入CSV头部
        csv << "date,time,open,high,low,close,volume,open_interest\n";

        // 写入数据
        for (const auto& record : data) {
            // 格式化日期：YYYY-MM-DD
            std::string dateStr = formatDate(record.date);
            
            // 格式化时间：HH:MM:SS
            int hour = record.time / 10000;
            int minute = (record.time / 100) % 100;
            int second = record.time % 100;
            
            std::ostringstream timeOss;
            timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                    << std::setfill('0') << std::setw(2) << minute << ":"
                    << std::setfill('0') << std::setw(2) << second;
            
            csv << dateStr << ","
                << timeOss.str() << ","
                << std::fixed << std::setprecision(2)  // 价格保留2位小数
                << record.open << ","
                << record.high << ","
                << record.low << ","
                << record.close << ","
                << record.volume << ","  // 成交量直接使用，不除以100
                << record.open_interest << "\n";  // 持仓量
        }

        csv.close();
        return true;
    }

    /**
     * @brief 格式化输出股票日线数据到控制台
     * 
     * @param data 日线数据向量
     */
    static void printDayData(const std::vector<DayLineData>& data) {
        if (data.empty()) {
            std::cout << "No data to display\n";
            return;
        }

        // 输出表头
        std::cout << std::left << std::setw(12) << "Date"
                  << std::right << std::setw(10) << "Open"
                  << std::setw(10) << "High"
                  << std::setw(10) << "Low"
                  << std::setw(10) << "Close"
                  << std::setw(15) << "Amount"
                  << std::setw(12) << "Volume" << "\n";
        std::cout << std::string(79, '-') << "\n";

        size_t totalRows = data.size();
        bool showAll = (totalRows <= 20);

        if (showAll) {
            // 完全输出
            for (const auto& record : data) {
                std::cout << std::left << std::setw(12) << formatDate(record.date)
                          << std::right << std::fixed << std::setprecision(3)
                          << std::setw(10) << (record.open / 100.0)
                          << std::setw(10) << (record.high / 100.0)
                          << std::setw(10) << (record.low / 100.0)
                          << std::setw(10) << (record.close / 100.0)
                          << std::setprecision(2)
                          << std::setw(15) << record.amount
                          << std::setw(12) << record.volume << "\n";
            }
        } else {
            // 输出前10行
            for (size_t i = 0; i < 10; i++) {
                const auto& record = data[i];
                std::cout << std::left << std::setw(12) << formatDate(record.date)
                          << std::right << std::fixed << std::setprecision(3)
                          << std::setw(10) << (record.open / 100.0)
                          << std::setw(10) << (record.high / 100.0)
                          << std::setw(10) << (record.low / 100.0)
                          << std::setw(10) << (record.close / 100.0)
                          << std::setprecision(2)
                          << std::setw(15) << record.amount
                          << std::setw(12) << record.volume << "\n";
            }
            // 输出省略号
            std::cout << std::left << std::setw(12) << "..."
                      << std::right << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(15) << "..."
                      << std::setw(12) << "..." << "\n";
            // 输出后10行
            for (size_t i = totalRows - 10; i < totalRows; i++) {
                const auto& record = data[i];
                std::cout << std::left << std::setw(12) << formatDate(record.date)
                          << std::right << std::fixed << std::setprecision(3)
                          << std::setw(10) << (record.open / 100.0)
                          << std::setw(10) << (record.high / 100.0)
                          << std::setw(10) << (record.low / 100.0)
                          << std::setw(10) << (record.close / 100.0)
                          << std::setprecision(2)
                          << std::setw(15) << record.amount
                          << std::setw(12) << record.volume << "\n";
            }
        }

        std::cout << "\nTotal: " << totalRows << " records\n";
    }

    /**
     * @brief 格式化输出期货日线数据到控制台
     * 
     * @param data 期货日线数据向量
     */
    static void printFuturesDayData(const std::vector<FuturesDayLineData>& data) {
        if (data.empty()) {
            std::cout << "No data to display\n";
            return;
        }

        // 输出表头
        std::cout << std::left << std::setw(12) << "Date"
                  << std::right << std::setw(10) << "Open"
                  << std::setw(10) << "High"
                  << std::setw(10) << "Low"
                  << std::setw(10) << "Close"
                  << std::setw(15) << "Open_interest"
                  << std::setw(12) << "Volume"
                  << std::setw(15) << "Settlement" << "\n";
        std::cout << std::string(94, '-') << "\n";

        size_t totalRows = data.size();
        bool showAll = (totalRows <= 20);

        if (showAll) {
            // 完全输出
            for (const auto& record : data) {
                std::cout << std::left << std::setw(12) << formatDate(record.date)
                          << std::right << std::fixed << std::setprecision(1)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(15) << record.open_interest
                          << std::setw(12) << record.volume
                          << std::setw(15) << record.settlement_price << "\n";
            }
        } else {
            // 输出前10行
            for (size_t i = 0; i < 10; i++) {
                const auto& record = data[i];
                std::cout << std::left << std::setw(12) << formatDate(record.date)
                          << std::right << std::fixed << std::setprecision(1)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(15) << record.open_interest
                          << std::setw(12) << record.volume
                          << std::setw(15) << record.settlement_price << "\n";
            }
            // 输出省略号
            std::cout << std::left << std::setw(12) << "..."
                      << std::right << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(15) << "..."
                      << std::setw(12) << "..."
                      << std::setw(15) << "..." << "\n";
            // 输出后10行
            for (size_t i = totalRows - 10; i < totalRows; i++) {
                const auto& record = data[i];
                std::cout << std::left << std::setw(12) << formatDate(record.date)
                          << std::right << std::fixed << std::setprecision(1)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(15) << record.open_interest
                          << std::setw(12) << record.volume
                          << std::setw(15) << record.settlement_price << "\n";
            }
        }

        std::cout << "\nTotal: " << totalRows << " records\n";
    }

    /**
     * @brief 格式化输出股票分钟线数据到控制台
     * 
     * @param data 分钟线数据向量
     */
    static void printMinuteData(const std::vector<MinuteLineData>& data) {
        if (data.empty()) {
            std::cout << "No data to display\n";
            return;
        }

        // 输出表头
        std::cout << std::left << std::setw(12) << "Date"
                  << std::setw(10) << "Time"
                  << std::right << std::setw(10) << "Open"
                  << std::setw(10) << "High"
                  << std::setw(10) << "Low"
                  << std::setw(10) << "Close"
                  << std::setw(15) << "Amount"
                  << std::setw(12) << "Volume" << "\n";
        std::cout << std::string(89, '-') << "\n";

        size_t totalRows = data.size();
        bool showAll = (totalRows <= 20);

        if (showAll) {
            // 完全输出
            for (const auto& record : data) {
                std::string dateStr = formatDate(record.date);
                int hour = record.time / 10000;
                int minute = (record.time / 100) % 100;
                int second = record.time % 100;
                std::ostringstream timeOss;
                timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                        << std::setfill('0') << std::setw(2) << minute << ":"
                        << std::setfill('0') << std::setw(2) << second;

                std::cout << std::left << std::setw(12) << dateStr
                          << std::setw(10) << timeOss.str()
                          << std::right << std::fixed << std::setprecision(2)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(15) << record.amount
                          << std::setw(12) << (record.volume / 100.0) << "\n";
            }
        } else {
            // 输出前10行
            for (size_t i = 0; i < 10; i++) {
                const auto& record = data[i];
                std::string dateStr = formatDate(record.date);
                int hour = record.time / 10000;
                int minute = (record.time / 100) % 100;
                int second = record.time % 100;
                std::ostringstream timeOss;
                timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                        << std::setfill('0') << std::setw(2) << minute << ":"
                        << std::setfill('0') << std::setw(2) << second;

                std::cout << std::left << std::setw(12) << dateStr
                          << std::setw(10) << timeOss.str()
                          << std::right << std::fixed << std::setprecision(2)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(15) << record.amount
                          << std::setw(12) << (record.volume / 100.0) << "\n";
            }
            // 输出省略号
            std::cout << std::left << std::setw(12) << "..."
                      << std::setw(10) << "..."
                      << std::right << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(15) << "..."
                      << std::setw(12) << "..." << "\n";
            // 输出后10行
            for (size_t i = totalRows - 10; i < totalRows; i++) {
                const auto& record = data[i];
                std::string dateStr = formatDate(record.date);
                int hour = record.time / 10000;
                int minute = (record.time / 100) % 100;
                int second = record.time % 100;
                std::ostringstream timeOss;
                timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                        << std::setfill('0') << std::setw(2) << minute << ":"
                        << std::setfill('0') << std::setw(2) << second;

                std::cout << std::left << std::setw(12) << dateStr
                          << std::setw(10) << timeOss.str()
                          << std::right << std::fixed << std::setprecision(2)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(15) << record.amount
                          << std::setw(12) << (record.volume / 100.0) << "\n";
            }
        }

        std::cout << "\nTotal: " << totalRows << " records\n";
    }

    /**
     * @brief 格式化输出期货分钟线数据到控制台
     * 
     * @param data 期货分钟线数据向量
     */
    static void printFuturesMinuteData(const std::vector<FuturesMinuteLineData>& data) {
        if (data.empty()) {
            std::cout << "No data to display\n";
            return;
        }

        // 输出表头
        std::cout << std::left << std::setw(12) << "Date"
                  << std::setw(10) << "Time"
                  << std::right << std::setw(10) << "Open"
                  << std::setw(10) << "High"
                  << std::setw(10) << "Low"
                  << std::setw(10) << "Close"
                  << std::setw(12) << "Volume"
                  << std::setw(15) << "Open_interest" << "\n";
        std::cout << std::string(89, '-') << "\n";

        size_t totalRows = data.size();
        bool showAll = (totalRows <= 20);

        if (showAll) {
            // 完全输出
            for (const auto& record : data) {
                std::string dateStr = formatDate(record.date);
                int hour = record.time / 10000;
                int minute = (record.time / 100) % 100;
                int second = record.time % 100;
                std::ostringstream timeOss;
                timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                        << std::setfill('0') << std::setw(2) << minute << ":"
                        << std::setfill('0') << std::setw(2) << second;

                std::cout << std::left << std::setw(12) << dateStr
                          << std::setw(10) << timeOss.str()
                          << std::right << std::fixed << std::setprecision(2)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(12) << record.volume
                          << std::setw(15) << record.open_interest << "\n";
            }
        } else {
            // 输出前10行
            for (size_t i = 0; i < 10; i++) {
                const auto& record = data[i];
                std::string dateStr = formatDate(record.date);
                int hour = record.time / 10000;
                int minute = (record.time / 100) % 100;
                int second = record.time % 100;
                std::ostringstream timeOss;
                timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                        << std::setfill('0') << std::setw(2) << minute << ":"
                        << std::setfill('0') << std::setw(2) << second;

                std::cout << std::left << std::setw(12) << dateStr
                          << std::setw(10) << timeOss.str()
                          << std::right << std::fixed << std::setprecision(2)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(12) << record.volume
                          << std::setw(15) << record.open_interest << "\n";
            }
            // 输出省略号
            std::cout << std::left << std::setw(12) << "..."
                      << std::setw(10) << "..."
                      << std::right << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(10) << "..."
                      << std::setw(12) << "..."
                      << std::setw(15) << "..." << "\n";
            // 输出后10行
            for (size_t i = totalRows - 10; i < totalRows; i++) {
                const auto& record = data[i];
                std::string dateStr = formatDate(record.date);
                int hour = record.time / 10000;
                int minute = (record.time / 100) % 100;
                int second = record.time % 100;
                std::ostringstream timeOss;
                timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                        << std::setfill('0') << std::setw(2) << minute << ":"
                        << std::setfill('0') << std::setw(2) << second;

                std::cout << std::left << std::setw(12) << dateStr
                          << std::setw(10) << timeOss.str()
                          << std::right << std::fixed << std::setprecision(2)
                          << std::setw(10) << record.open
                          << std::setw(10) << record.high
                          << std::setw(10) << record.low
                          << std::setw(10) << record.close
                          << std::setw(12) << record.volume
                          << std::setw(15) << record.open_interest << "\n";
            }
        }

        std::cout << "\nTotal: " << totalRows << " records\n";
    }

    /**
     * @brief 将股票日线数据转换为JSON格式
     */
    static std::string toJson(const std::vector<DayLineData>& data) {
        std::ostringstream json;
        json << "{\"code\":0,\"data\":[";
        bool first = true;
        for (const auto& record : data) {
            if (!first) json << ",";
            first = false;
            json << "{"
                 << "\"date\":\"" << formatDate(record.date) << "\","
                 << std::fixed << std::setprecision(3)
                 << "\"open\":" << (record.open / 100.0) << ","
                 << "\"high\":" << (record.high / 100.0) << ","
                 << "\"low\":" << (record.low / 100.0) << ","
                 << "\"close\":" << (record.close / 100.0) << ","
                 << std::setprecision(2)
                 << "\"amount\":" << record.amount << ","
                 << "\"volume\":" << record.volume
                 << "}";
        }
        json << "],\"total\":" << data.size() << "}";
        return json.str();
    }

    /**
     * @brief 将期货日线数据转换为JSON格式
     */
    static std::string toJson(const std::vector<FuturesDayLineData>& data) {
        std::ostringstream json;
        json << "{\"code\":0,\"data\":[";
        bool first = true;
        for (const auto& record : data) {
            if (!first) json << ",";
            first = false;
            json << "{"
                 << "\"date\":\"" << formatDate(record.date) << "\","
                 << std::fixed << std::setprecision(1)
                 << "\"open\":" << record.open << ","
                 << "\"high\":" << record.high << ","
                 << "\"low\":" << record.low << ","
                 << "\"close\":" << record.close << ","
                 << "\"open_interest\":" << record.open_interest << ","
                 << "\"volume\":" << record.volume << ","
                 << "\"settlement_price\":" << record.settlement_price
                 << "}";
        }
        json << "],\"total\":" << data.size() << "}";
        return json.str();
    }

    /**
     * @brief 将股票分钟线数据转换为JSON格式
     */
    static std::string toJson(const std::vector<MinuteLineData>& data) {
        std::ostringstream json;
        json << "{\"code\":0,\"data\":[";
        bool first = true;
        for (const auto& record : data) {
            if (!first) json << ",";
            first = false;
            std::string dateStr = formatDate(record.date);
            int hour = record.time / 10000;
            int minute = (record.time / 100) % 100;
            int second = record.time % 100;
            std::ostringstream timeOss;
            timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                    << std::setfill('0') << std::setw(2) << minute << ":"
                    << std::setfill('0') << std::setw(2) << second;

            json << "{"
                 << "\"date\":\"" << dateStr << "\","
                 << "\"time\":\"" << timeOss.str() << "\","
                 << std::fixed << std::setprecision(2)
                 << "\"open\":" << record.open << ","
                 << "\"high\":" << record.high << ","
                 << "\"low\":" << record.low << ","
                 << "\"close\":" << record.close << ","
                 << "\"amount\":" << record.amount << ","
                 << "\"volume\":" << (record.volume / 100.0)
                 << "}";
        }
        json << "],\"total\":" << data.size() << "}";
        return json.str();
    }

    /**
     * @brief 将期货分钟线数据转换为JSON格式
     */
    static std::string toJson(const std::vector<FuturesMinuteLineData>& data) {
        std::ostringstream json;
        json << "{\"code\":0,\"data\":[";
        bool first = true;
        for (const auto& record : data) {
            if (!first) json << ",";
            first = false;
            std::string dateStr = formatDate(record.date);
            int hour = record.time / 10000;
            int minute = (record.time / 100) % 100;
            int second = record.time % 100;
            std::ostringstream timeOss;
            timeOss << std::setfill('0') << std::setw(2) << hour << ":"
                    << std::setfill('0') << std::setw(2) << minute << ":"
                    << std::setfill('0') << std::setw(2) << second;

            json << "{"
                 << "\"date\":\"" << dateStr << "\","
                 << "\"time\":\"" << timeOss.str() << "\","
                 << std::fixed << std::setprecision(2)
                 << "\"open\":" << record.open << ","
                 << "\"high\":" << record.high << ","
                 << "\"low\":" << record.low << ","
                 << "\"close\":" << record.close << ","
                 << "\"volume\":" << record.volume << ","
                 << "\"open_interest\":" << record.open_interest
                 << "}";
        }
        json << "],\"total\":" << data.size() << "}";
        return json.str();
    }

private:
    /**
     * @brief 格式化日期：YYYYMMDD -> YYYY-MM-DD
     * 
     * @param date 日期（YYYYMMDD格式）
     * @return 格式化后的日期字符串
     */
    static std::string formatDate(uint32_t date) {
        std::ostringstream oss;
        oss << (date / 10000) << "-"
            << std::setfill('0') << std::setw(2) << ((date / 100) % 100) << "-"
            << std::setfill('0') << std::setw(2) << (date % 100);
        return oss.str();
    }

    /**
     * @brief 格式化分钟线日期时间：YYYYMMDD + HHMMSS -> YYYY-MM-DD HH:MM:SS
     * 
     * @param date 日期（YYYYMMDD格式）
     * @param time 时间（HHMMSS格式）
     * @return 格式化后的日期时间字符串
     */
    static std::string formatMinuteDateTime(uint32_t date, uint32_t time) {
        std::ostringstream oss;
        oss << formatDate(date) << " "
            << std::setfill('0') << std::setw(2) << (time / 10000) << ":"
            << std::setfill('0') << std::setw(2) << ((time / 100) % 100) << ":"
            << std::setfill('0') << std::setw(2) << (time % 100);
        return oss.str();
    }
};

/**
 * @brief 简单的HTTP服务器类
 */
class SimpleHttpServer {
private:
    int port;
    int serverSocket;
    std::string tdxPath;

    void sendResponse(int clientSocket, const std::string& content, const std::string& contentType = "application/json") {
        std::ostringstream response;
        response << "HTTP/1.1 200 OK\r\n"
                 << "Content-Type: " << contentType << "; charset=utf-8\r\n"
                 << "Access-Control-Allow-Origin: *\r\n"
                 << "Content-Length: " << content.length() << "\r\n"
                 << "Connection: close\r\n"
                 << "\r\n"
                 << content;

        std::string responseStr = response.str();
        #ifdef _WIN32
        send(clientSocket, responseStr.c_str(), responseStr.length(), 0);
        closesocket(clientSocket);
        #else
        write(clientSocket, responseStr.c_str(), responseStr.length());
        close(clientSocket);
        #endif
    }

    void sendError(int clientSocket, int code, const std::string& message) {
        std::ostringstream json;
        json << "{\"code\":" << code << ",\"message\":\"" << message << "\"}";
        sendResponse(clientSocket, json.str());
    }

    std::map<std::string, std::string> parseParams(const std::string& query) {
        std::map<std::string, std::string> params;
        size_t pos = 0;
        while (pos < query.length()) {
            size_t eqPos = query.find('=', pos);
            if (eqPos == std::string::npos) break;
            size_t ampPos = query.find('&', eqPos);
            if (ampPos == std::string::npos) ampPos = query.length();
            
            std::string key = query.substr(pos, eqPos - pos);
            std::string value = query.substr(eqPos + 1, ampPos - eqPos - 1);
            params[key] = value;
            pos = ampPos + 1;
        }
        return params;
    }

    std::string urlDecode(const std::string& str) {
        std::string result;
        for (size_t i = 0; i < str.length(); i++) {
            if (str[i] == '%' && i + 2 < str.length()) {
                int value = 0;
                std::istringstream is(str.substr(i + 1, 2));
                if (is >> std::hex >> value) {
                    result += static_cast<char>(value);
                    i += 2;
                } else {
                    result += str[i];
                }
            } else if (str[i] == '+') {
                result += ' ';
            } else {
                result += str[i];
            }
        }
        return result;
    }

    void handleRequest(int clientSocket, const std::string& request) {
        size_t firstLineEnd = request.find("\r\n");
        if (firstLineEnd == std::string::npos) {
            sendError(clientSocket, 400, "Bad Request");
            return;
        }

        std::string requestLine = request.substr(0, firstLineEnd);
        size_t space1 = requestLine.find(' ');
        size_t space2 = requestLine.find(' ', space1 + 1);
        if (space1 == std::string::npos || space2 == std::string::npos) {
            sendError(clientSocket, 400, "Bad Request");
            return;
        }

        std::string method = requestLine.substr(0, space1);
        std::string path = requestLine.substr(space1 + 1, space2 - space1 - 1);

        if (method != "GET") {
            sendError(clientSocket, 405, "Method Not Allowed");
            return;
        }

        size_t queryPos = path.find('?');
        std::string endpoint = queryPos == std::string::npos ? path : path.substr(0, queryPos);
        std::string query = queryPos == std::string::npos ? "" : path.substr(queryPos + 1);

        auto params = parseParams(query);

        if (endpoint == "/api/data") {
            handleDataApi(clientSocket, params);
        } else if (endpoint == "/" || endpoint == "/api") {
            sendApiDoc(clientSocket);
        } else {
            sendError(clientSocket, 404, "Not Found");
        }
    }

    void handleDataApi(int clientSocket, const std::map<std::string, std::string>& params) {
        if (params.find("code") == params.end() || 
            params.find("type") == params.end() ||
            params.find("start") == params.end() ||
            params.find("end") == params.end()) {
            sendError(clientSocket, 400, "Missing required parameters: code, type, start, end");
            return;
        }

        std::string code = urlDecode(params.at("code"));
        std::string dataType = urlDecode(params.at("type"));
        std::string startDateStr = urlDecode(params.at("start"));
        std::string endDateStr = urlDecode(params.at("end"));

        if (dataType != "day" && dataType != "lc1" && dataType != "lc5") {
            sendError(clientSocket, 400, "Invalid data type. Use 'day', 'lc1', or 'lc5'");
            return;
        }

        uint32_t startDate, endDate;
        try {
            startDate = std::stoul(startDateStr);
            endDate = std::stoul(endDateStr);
        } catch (...) {
            sendError(clientSocket, 400, "Invalid date format. Use YYYYMMDD");
            return;
        }

        if (startDate > endDate) {
            sendError(clientSocket, 400, "Start date must be <= end date");
            return;
        }

        std::string filepath = TdxDataReader::findDataFile(code, dataType, tdxPath);
        if (filepath.empty()) {
            sendError(clientSocket, 404, "Could not determine data file path");
            return;
        }

        bool fileExists = false;
        #if USE_FILESYSTEM
            fileExists = fs::exists(filepath);
        #else
            #ifdef _WIN32
                std::ifstream testFile(filepath.c_str(), std::ios::binary);
                fileExists = testFile.good();
                testFile.close();
            #else
                struct stat info;
                fileExists = (stat(filepath.c_str(), &info) == 0);
            #endif
        #endif

        if (!fileExists) {
            sendError(clientSocket, 404, "Data file not found");
            return;
        }

        bool isFutures = TdxDataReader::isFuturesFile(filepath);
        std::string jsonResponse;

        if (dataType == "day") {
            if (isFutures) {
                std::vector<FuturesDayLineData> data;
                if (TdxDataReader::readFuturesDayData(filepath, startDate, endDate, data)) {
                    jsonResponse = CsvExporter::toJson(data);
                } else {
                    sendError(clientSocket, 500, "Failed to read futures day data");
                    return;
                }
            } else {
                std::vector<DayLineData> data;
                if (TdxDataReader::readDayData(filepath, startDate, endDate, data)) {
                    jsonResponse = CsvExporter::toJson(data);
                } else {
                    sendError(clientSocket, 500, "Failed to read stock day data");
                    return;
                }
            }
        } else {
            if (isFutures) {
                std::vector<FuturesMinuteLineData> data;
                if (TdxDataReader::readFuturesMinuteData(filepath, startDate, endDate, data)) {
                    jsonResponse = CsvExporter::toJson(data);
                } else {
                    sendError(clientSocket, 500, "Failed to read futures minute data");
                    return;
                }
            } else {
                std::vector<MinuteLineData> data;
                if (TdxDataReader::readMinuteData(filepath, startDate, endDate, data)) {
                    jsonResponse = CsvExporter::toJson(data);
                } else {
                    sendError(clientSocket, 500, "Failed to read stock minute data");
                    return;
                }
            }
        }

        sendResponse(clientSocket, jsonResponse);
    }

    void sendApiDoc(int clientSocket) {
        std::ostringstream html;
        html << "<!DOCTYPE html><html><head><meta charset='utf-8'><title>TDXData API</title>"
             << "<style>body{font-family:Arial,sans-serif;max-width:800px;margin:50px auto;padding:20px;}"
             << "h1{color:#333;}code{background:#f4f4f4;padding:2px 6px;border-radius:3px;}"
             << "pre{background:#f4f4f4;padding:15px;border-radius:5px;overflow-x:auto;}"
             << ".endpoint{margin:20px 0;padding:15px;border-left:4px solid #007bff;background:#f8f9fa;}"
             << "</style></head><body>"
             << "<h1>TDXData API 文档</h1>"
             << "<div class='endpoint'>"
             << "<h2>GET /api/data</h2>"
             << "<p>获取股票或期货数据</p>"
             << "<h3>参数：</h3>"
             << "<ul>"
             << "<li><code>code</code> - 股票或期货代码（必需）</li>"
             << "<li><code>type</code> - 数据类型：day（日线）、lc1（1分钟）、lc5（5分钟）（必需）</li>"
             << "<li><code>start</code> - 开始日期 YYYYMMDD（必需）</li>"
             << "<li><code>end</code> - 结束日期 YYYYMMDD（必需）</li>"
             << "</ul>"
             << "<h3>示例：</h3>"
             << "<pre>GET /api/data?code=600666&type=day&start=20250101&end=20251231</pre>"
             << "<pre>GET /api/data?code=m2605&type=lc1&start=20250101&end=20250131</pre>"
             << "<h3>响应格式：</h3>"
             << "<pre>{\n"
             << "  \"code\": 0,\n"
             << "  \"data\": [\n"
             << "    {\"date\": \"2025-01-01\", \"open\": 30.0, \"high\": 30.5, ...},\n"
             << "    ...\n"
             << "  ],\n"
             << "  \"total\": 100\n"
             << "}</pre>"
             << "</div>"
             << "</body></html>";
        sendResponse(clientSocket, html.str(), "text/html");
    }

public:
    SimpleHttpServer(int p, const std::string& path) : port(p), serverSocket(-1), tdxPath(path) {}

    bool start() {
        #ifdef _WIN32
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            std::cerr << "WSAStartup failed\n";
            return false;
        }
        #endif

        serverSocket = socket(AF_INET, SOCK_STREAM, 0);
        if (serverSocket < 0) {
            std::cerr << "Failed to create socket\n";
            return false;
        }

        int opt = 1;
        #ifdef _WIN32
        setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, (char*)&opt, sizeof(opt));
        #else
        setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
        #endif

        struct sockaddr_in address;
        memset(&address, 0, sizeof(address));
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(port);

        if (bind(serverSocket, (struct sockaddr*)&address, sizeof(address)) < 0) {
            std::cerr << "Failed to bind to port " << port << "\n";
            #ifdef _WIN32
            closesocket(serverSocket);
            WSACleanup();
            #else
            close(serverSocket);
            #endif
            return false;
        }

        if (listen(serverSocket, 10) < 0) {
            std::cerr << "Failed to listen on port " << port << "\n";
            #ifdef _WIN32
            closesocket(serverSocket);
            WSACleanup();
            #else
            close(serverSocket);
            #endif
            return false;
        }

        std::cout << "HTTP server started on http://0.0.0.0:" << port << std::endl;
        std::cout << "API endpoint: http://localhost:" << port << "/api/data" << std::endl;
        std::cout << "API documentation: http://localhost:" << port << "/api" << std::endl;

        while (true) {
            struct sockaddr_in clientAddr;
            #ifdef _WIN32
            int addrLen = sizeof(clientAddr);
            #else
            socklen_t addrLen = sizeof(clientAddr);
            #endif
            int clientSocket = accept(serverSocket, (struct sockaddr*)&clientAddr, &addrLen);

            if (clientSocket < 0) {
                continue;
            }

            char buffer[4096] = {0};
            #ifdef _WIN32
            int bytesRead = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);
            #else
            int bytesRead = read(clientSocket, buffer, sizeof(buffer) - 1);
            #endif

            if (bytesRead > 0) {
                std::string request(buffer, bytesRead);
                handleRequest(clientSocket, request);
            } else {
                #ifdef _WIN32
                closesocket(clientSocket);
                #else
                close(clientSocket);
                #endif
            }
        }

        return true;
    }

    ~SimpleHttpServer() {
        if (serverSocket >= 0) {
            #ifdef _WIN32
            closesocket(serverSocket);
            WSACleanup();
            #else
            close(serverSocket);
            #endif
        }
    }
};

/**
 * @brief 打印程序使用说明
 * 
 * @param programName 程序名称
 */
void printUsage(const char* programName) {
    std::cout << "Usage: " << programName << " [options]\n"
              << "Options:\n"
              << "  -c, --code CODE         股票或期货代码 (例如: 600666, sz000888, 920088, m2605)\n"
              << "  -t, --type TYPE         数据类型: day(日线), lc1(1分钟), lc5(5分钟)\n"
              << "  -s, --start DATE        开始日期 YYYYMMDD (例如: 20250101)\n"
              << "  -e, --end DATE          结束日期 YYYYMMDD (例如: 20251231)\n"
              << "  -o, --output FILE       输出CSV文件路径 (可选，不指定则输出到控制台)\n"
              << "  -p, --path PATH         通达信安装路径 (可选，默认自动查找)\n"
              << "  --port PORT             启动HTTP服务器监听端口 (可选，指定后启动Web服务模式)\n"
              << "  -h, --help              显示帮助信息\n"
              << "\n"
              << "Examples:\n"
              << "  " << programName << " -c 600666 -t day -s 20250101 -e 20251231 -o 600666.csv\n"
              << "  " << programName << " -c 920088 -t lc1 -s 20250101 -e 20250131 -o 920088_1min.csv\n"
              << "  " << programName << " -c sz000888 -t day -s 20250101 -e 20251231 -p D:/new_tdx\n"
              << "  " << programName << " -c m2605 -t day -s 20250101 -e 20251231 -o m2605.csv -p D:/new_tdx\n"
              << "  " << programName << " --port 8080 -p D:/new_tdx\n";
}

/**
 * @brief 主函数
 * 
 * 程序入口，负责解析命令行参数并执行数据读取和导出操作
 */
int main(int argc, char* argv[]) {
    // 设置Windows控制台为UTF-8编码，解决中文乱码问题
    #ifdef _WIN32
    SetConsoleOutputCP(65001);  // 设置输出代码页为UTF-8
    SetConsoleCP(65001);         // 设置输入代码页为UTF-8
    #endif

    // 命令行参数变量
    std::string code;              // 股票或期货代码
    std::string dataType = "day";  // 数据类型（默认日线）
    std::string startDateStr;      // 开始日期字符串
    std::string endDateStr;        // 结束日期字符串
    std::string outputFile;  // 输出文件路径（空字符串表示输出到控制台）
    std::string tdxPath;           // 通达信安装路径（可选）
    int httpPort = 0;              // HTTP服务器端口（0表示不启动服务器）

    // 解析命令行参数
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "-c" || arg == "--code") {
            if (i + 1 < argc) {
                code = argv[++i];
            } else {
                std::cerr << "Error: -c requires a code argument\n";
                return 1;
            }
        } else if (arg == "-t" || arg == "--type") {
            if (i + 1 < argc) {
                dataType = argv[++i];
            } else {
                std::cerr << "Error: -t requires a type argument\n";
                return 1;
            }
        } else if (arg == "-s" || arg == "--start") {
            if (i + 1 < argc) {
                startDateStr = argv[++i];
            } else {
                std::cerr << "Error: -s requires a date argument\n";
                return 1;
            }
        } else if (arg == "-e" || arg == "--end") {
            if (i + 1 < argc) {
                endDateStr = argv[++i];
            } else {
                std::cerr << "Error: -e requires a date argument\n";
                return 1;
            }
        } else if (arg == "-o" || arg == "--output") {
            if (i + 1 < argc) {
                outputFile = argv[++i];
            } else {
                std::cerr << "Error: -o requires a file argument\n";
                return 1;
            }
        } else if (arg == "-p" || arg == "--path") {
            if (i + 1 < argc) {
                tdxPath = argv[++i];
            } else {
                std::cerr << "Error: -p requires a path argument\n";
                return 1;
            }
        } else if (arg == "--port") {
            if (i + 1 < argc) {
                try {
                    httpPort = std::stoi(argv[++i]);
                    if (httpPort <= 0 || httpPort > 65535) {
                        std::cerr << "Error: Invalid port number. Must be between 1 and 65535\n";
                        return 1;
                    }
                } catch (...) {
                    std::cerr << "Error: Invalid port number\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --port requires a port number\n";
                return 1;
            }
        }
    }

    // 如果指定了端口，启动HTTP服务器
    if (httpPort > 0) {
        SimpleHttpServer server(httpPort, tdxPath);
        std::cout << "Starting HTTP server on port " << httpPort << "...\n";
        server.start();
        return 0;
    }

    // 验证必需参数（命令行模式）
    if (code.empty() || startDateStr.empty() || endDateStr.empty()) {
        std::cerr << "Error: Missing required parameters\n";
        printUsage(argv[0]);
        return 1;
    }

    // 验证数据类型
    if (dataType != "day" && dataType != "lc1" && dataType != "lc5") {
        std::cerr << "Error: Invalid data type. Use 'day', 'lc1', or 'lc5'\n";
        return 1;
    }

    // 解析日期
    uint32_t startDate, endDate;
    try {
        startDate = std::stoul(startDateStr);
        endDate = std::stoul(endDateStr);
    } catch (...) {
        std::cerr << "Error: Invalid date format. Use YYYYMMDD\n";
        return 1;
    }

    if (startDate > endDate) {
        std::cerr << "Error: Start date must be <= end date\n";
        return 1;
    }

    // 查找数据文件
    std::string filepath = TdxDataReader::findDataFile(code, dataType, tdxPath);
    
    if (filepath.empty()) {
        std::cerr << "Error: Could not determine data file path\n";
        return 1;
    }

    std::cout << "Reading data from: " << filepath << std::endl;

    // 检查文件是否存在（跨平台兼容）
    bool fileExists = false;
    #if USE_FILESYSTEM
        // C++17或GCC 8+：使用filesystem库
        fileExists = fs::exists(filepath);
    #else
        // C++11兼容：使用传统方法
        #ifdef _WIN32
            // Windows: 使用文件流检查
            std::ifstream testFile(filepath.c_str(), std::ios::binary);
            fileExists = testFile.good();
            testFile.close();
        #else
            // Linux/Unix: 使用stat函数
            struct stat info;
            fileExists = (stat(filepath.c_str(), &info) == 0);
        #endif
    #endif
    
    if (!fileExists) {
        std::cerr << "Error: Data file not found: " << filepath << std::endl;
        std::cerr << "Please check:\n"
                  << "  1. The stock code is correct\n"
                  << "  2. The TDX path is correct (use -p to specify)\n"
                  << "  3. The data file exists in TDX installation directory\n";
        return 1;
    }

    // 判断是否为期货文件
    bool isFutures = TdxDataReader::isFuturesFile(filepath);

    // 读取数据
    bool success = false;
    bool outputToConsole = outputFile.empty();  // 如果没有指定输出文件，则输出到控制台
    
    if (dataType == "day") {
        if (isFutures) {
            // 期货日线数据
            std::vector<FuturesDayLineData> data;
            success = TdxDataReader::readFuturesDayData(filepath, startDate, endDate, data);
            
            if (success && !data.empty()) {
                if (outputToConsole) {
                    CsvExporter::printFuturesDayData(data);
                } else {
                    std::cout << "Found " << data.size() << " futures records\n";
                    success = CsvExporter::exportFuturesDayData(data, outputFile);
                    if (success) {
                        std::cout << "Futures data exported to: " << outputFile << std::endl;
                    }
                }
            } else if (success && data.empty()) {
                std::cout << "No futures data found in the specified date range\n";
            }
        } else {
            // 股票日线数据
            std::vector<DayLineData> data;
            success = TdxDataReader::readDayData(filepath, startDate, endDate, data);
            
            if (success && !data.empty()) {
                if (outputToConsole) {
                    CsvExporter::printDayData(data);
                } else {
                    std::cout << "Found " << data.size() << " stock records\n";
                    success = CsvExporter::exportDayData(data, outputFile);
                    if (success) {
                        std::cout << "Stock data exported to: " << outputFile << std::endl;
                    }
                }
            } else if (success && data.empty()) {
                std::cout << "No stock data found in the specified date range\n";
            }
        }
    } else { // 分钟线数据（lc1或lc5）
        if (isFutures) {
            // 期货分钟线数据
            std::vector<FuturesMinuteLineData> data;
            success = TdxDataReader::readFuturesMinuteData(filepath, startDate, endDate, data);
            
            if (success && !data.empty()) {
                if (outputToConsole) {
                    CsvExporter::printFuturesMinuteData(data);
                } else {
                    std::cout << "Found " << data.size() << " futures minute records\n";
                    success = CsvExporter::exportFuturesMinuteData(data, outputFile);
                    if (success) {
                        std::cout << "Futures minute data exported to: " << outputFile << std::endl;
                    }
                }
            } else if (success && data.empty()) {
                std::cout << "No futures minute data found in the specified date range\n";
            }
        } else {
            // 股票分钟线数据
            std::vector<MinuteLineData> data;
            success = TdxDataReader::readMinuteData(filepath, startDate, endDate, data);
            
            if (success && !data.empty()) {
                if (outputToConsole) {
                    CsvExporter::printMinuteData(data);
                } else {
                    std::cout << "Found " << data.size() << " stock minute records\n";
                    success = CsvExporter::exportMinuteData(data, outputFile);
                    if (success) {
                        std::cout << "Stock minute data exported to: " << outputFile << std::endl;
                    }
                }
            } else if (success && data.empty()) {
                std::cout << "No stock minute data found in the specified date range\n";
            }
        }
    }

    if (!success) {
        std::cerr << "Error: Failed to read or export data\n";
        return 1;
    }

    return 0;
}

