# TDXData HTTP API 文档

## 概述

TDXData 提供HTTP API接口，支持通过RESTful API获取股票和期货数据，返回标准JSON格式。

## 启动服务器

使用 `--port` 参数启动HTTP服务器：

```bash
tdxdata --port 8080 -p D:/new_tdx
```

服务器将在 `0.0.0.0:8080` 上监听请求。

## API 端点

### GET /api/data

获取股票或期货数据（JSON格式）

#### 请求参数

| 参数 | 类型 | 必需 | 说明 |
|------|------|------|------|
| code | string | 是 | 股票或期货代码 |
| type | string | 是 | 数据类型：`day`（日线）、`lc1`（1分钟）、`lc5`（5分钟） |
| start | string | 是 | 开始日期，格式：YYYYMMDD |
| end | string | 是 | 结束日期，格式：YYYYMMDD |

#### 请求示例

```bash
# 获取股票日线数据
curl "http://localhost:8080/api/data?code=600666&type=day&start=20250101&end=20251231"

# 获取期货分钟线数据
curl "http://localhost:8080/api/data?code=m2605&type=lc1&start=20250101&end=20250131"
```

#### 响应格式

**成功响应（股票日线）：**
```json
{
  "code": 0,
  "data": [
    {
      "date": "2025-01-01",
      "open": 30.000,
      "high": 30.500,
      "low": 29.900,
      "close": 30.200,
      "amount": 1234567890.00,
      "volume": 1000000
    }
  ],
  "total": 100
}
```

**成功响应（期货日线）：**
```json
{
  "code": 0,
  "data": [
    {
      "date": "2025-01-01",
      "open": 3000.0,
      "high": 3050.0,
      "low": 2990.0,
      "close": 3020.0,
      "open_interest": 100000,
      "volume": 50000,
      "settlement_price": 3010.0
    }
  ],
  "total": 100
}
```

**成功响应（股票分钟线）：**
```json
{
  "code": 0,
  "data": [
    {
      "date": "2025-01-01",
      "time": "09:30:00",
      "open": 30.00,
      "high": 30.05,
      "low": 29.98,
      "close": 30.02,
      "amount": 123456.00,
      "volume": 100.00
    }
  ],
  "total": 1000
}
```

**成功响应（期货分钟线）：**
```json
{
  "code": 0,
  "data": [
    {
      "date": "2025-01-01",
      "time": "09:30:00",
      "open": 3000.00,
      "high": 3005.00,
      "low": 2998.00,
      "close": 3002.00,
      "volume": 100,
      "open_interest": 1000
    }
  ],
  "total": 1000
}
```

**错误响应：**
```json
{
  "code": 400,
  "message": "Missing required parameters: code, type, start, end"
}
```

#### 错误代码

- `400`: 请求参数错误
- `404`: 数据文件未找到
- `500`: 服务器内部错误

### GET /api 或 GET /

访问API文档页面（HTML格式）

#### 请求示例

```bash
curl "http://localhost:8080/api"
```

## CORS 支持

API支持跨域请求（CORS），响应头包含 `Access-Control-Allow-Origin: *`。

## 注意事项

1. HTTP服务器模式不需要提供 `-c`, `-t`, `-s`, `-e` 参数
2. 所有数据通过API请求参数提供
3. 服务器会持续运行，直到程序被终止（Ctrl+C）
4. 建议在生产环境中使用反向代理（如Nginx）进行负载均衡和安全加固

