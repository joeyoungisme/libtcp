# libtcp 設計文件 (DESIGN.md)

## 1. 架構概觀 (Architecture Overview)

### 技術決策
- **C 標準**: C11
- **平台**: Linux (user space)
- **網路協議**: IPv4/IPv6 (分開處理，使用者指定其中一種)
- **I/O 模型**: epoll + 非阻塞 socket
- **併發模型**: I/O 執行緒 + 使用者回呼執行緒池
- **目標連線數**: 1000 連線
- **加密**: 暫不支援 TLS

### 核心元件
```
┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐
│   I/O Thread    │───▶│  Event Queue    │───▶│ Callback Pool   │
│  (epoll loop)   │    │                 │    │   (threads)     │
└─────────────────┘    └─────────────────┘    └─────────────────┘
         │                        ▲                      │
         ▼                        │                      ▼
┌─────────────────┐              │              ┌─────────────────┐
│ Socket Manager  │──────────────┘              │  User Callbacks │
│ (accept/read/   │                             │ (on_connected/  │
│  write/close)   │                             │  on_data/etc)   │
└─────────────────┘                             └─────────────────┘
```

## 2. I/O 與併發模型 (I/O & Concurrency Model)

### I/O 執行緒設計
- **單一 I/O 執行緒**: 負責 epoll 事件迴圈、socket 操作
- **非阻塞 socket**: 所有 socket 設為 O_NONBLOCK
- **epoll ET 模式**: 使用 Edge-Triggered 以提高效能
- **epoll 超時**: 100ms (可調參數)

### 回呼執行緒池
- **執行緒池大小**: 4 執行緒 (可調參數)
- **事件佇列**: 無鎖環形緩衝區，容量 1024 個事件
- **工作分派**: I/O 執行緒將回呼事件放入佇列，執行緒池取出並執行

### 執行緒安全策略
- **I/O 執行緒獨占**: 所有 socket 操作僅在 I/O 執行緒中進行
- **回呼執行緒**: 使用者回呼在執行緒池中並行執行
- **共享資料保護**: 使用 mutex 保護 client 列表、統計資訊
- **無鎖設計**: 事件佇列使用原子操作實現

## 3. 回呼設計 (Callback Design)

### 回呼契約
```c
// 連線事件
typedef void (*tcp_on_client_connected_t)(tcp_server_t* server, tcp_client_info_t* client_info);
typedef void (*tcp_on_client_disconnected_t)(tcp_server_t* server, tcp_client_info_t* client_info);

// 資料事件  
typedef void (*tcp_on_data_received_t)(tcp_server_t* server, tcp_client_info_t* client_info, 
                                       const char* data, size_t len);

// 錯誤事件
typedef void (*tcp_on_error_t)(tcp_server_t* server, tcp_client_info_t* client_info, 
                               tcp_error_code_t error_code, const char* error_msg);

// Client 回呼
typedef void (*tcp_client_on_connected_t)(tcp_client_t* client);
typedef void (*tcp_client_on_data_t)(tcp_client_t* client, const char* data, size_t len);
typedef void (*tcp_client_on_disconnected_t)(tcp_client_t* client);
typedef void (*tcp_client_on_error_t)(tcp_client_t* client, tcp_error_code_t error_code, const char* error_msg);
```

### 回呼執行語義
- **執行緒**: 回呼在執行緒池中執行，非 I/O 執行緒
- **可重入性**: 同一個 client 的回呼不會並行執行，但不同 client 的回呼可並行
- **資料生命週期**: 傳入回呼的 `data` 指標僅在回呼執行期間有效，使用者需要複製
- **非阻塞原則**: 回呼不應長時間阻塞，建議 < 10ms

## 4. 錯誤模型 (Error Model)

### 錯誤分類
```c
typedef enum {
    TCP_ERROR_NONE = 0,
    
    // 網路錯誤 (1xx)
    TCP_ERROR_CONNECTION_REFUSED = 101,
    TCP_ERROR_CONNECTION_TIMEOUT = 102,
    TCP_ERROR_CONNECTION_RESET = 103,
    TCP_ERROR_NETWORK_UNREACHABLE = 104,
    
    // 系統資源錯誤 (2xx)  
    TCP_ERROR_OUT_OF_MEMORY = 201,
    TCP_ERROR_TOO_MANY_OPEN_FILES = 202,
    TCP_ERROR_INSUFFICIENT_RESOURCES = 203,
    
    // I/O 錯誤 (3xx)
    TCP_ERROR_WRITE_BUFFER_FULL = 301,
    TCP_ERROR_READ_FAILED = 302,
    TCP_ERROR_WRITE_FAILED = 303,
    
    // API 使用錯誤 (4xx)
    TCP_ERROR_INVALID_ARGUMENT = 401,
    TCP_ERROR_INVALID_STATE = 402,
    TCP_ERROR_CLIENT_NOT_FOUND = 403,
    
    // 解析錯誤 (5xx)
    TCP_ERROR_ADDRESS_PARSE_FAILED = 501,
    TCP_ERROR_PORT_INVALID = 502
} tcp_error_code_t;
```

### 錯誤上報機制
- **同步返回**: API 函式返回錯誤碼
- **非同步回呼**: 透過 `on_error` 回呼通知
- **錯誤處理策略**: 資源不足時立即回報錯誤並取消連線需求

## 5. 資源生命週期 (Resource Lifecycle)

### Server 生命週期
```
tcp_server_create() → tcp_server_bind() → tcp_server_start() → tcp_server_stop() → tcp_server_destroy()
```

### Client 管理
- **連線建立**: accept() 成功後創建 `tcp_client_info_t`
- **資料緩衝**: 每個 client 維護獨立的接收/發送緩衝區
- **連線清理**: 
  - 正常關閉: FIN/ACK 握手完成後釋放
  - 異常關閉: RST 或超時後立即釋放
  - 主動關閉: `tcp_server_close_client()` 發送 FIN 並標記待清理

### 記憶體管理
- **自動釋放**: libtcp 負責所有內部資源的釋放
- **使用者責任**: 使用者在回呼中如需保存資料，應自行複製
- **緩衝區**: 接收緩衝 4KB，發送緩衝 2KB (per client)

## 6. 黏包處理 (Packet Framing)

### 分包重組策略
- **接收緩衝**: 維護 per-client 的接收緩衝區
- **不完整封包**: 暫存於緩衝區，等待更多資料
- **完整封包**: 觸發 `on_data_received` 回呼
- **緩衝區管理**: 滿時觸發 `TCP_ERROR_READ_BUFFER_FULL`

### 封包邊界
- **原始資料流**: 不對資料進行封包邊界解析
- **使用者責任**: 應用層協議的封包邊界由使用者處理
- **資料完整性**: 保證 TCP 資料流的順序和完整性

## 7. 可調參數 (Tunable Parameters)

### 效能參數
```c
typedef struct {
    int max_connections;           // 最大連線數 (預設: 1000)
    int epoll_timeout_ms;         // epoll 超時 (預設: 100ms)
    int thread_pool_size;         // 回呼執行緒池大小 (預設: 4)
    int event_queue_size;         // 事件佇列容量 (預設: 1024)
    int rx_buffer_size;           // 接收緩衝大小 (預設: 4KB)
    int tx_buffer_size;           // 發送緩衝大小 (預設: 2KB)
    int connection_timeout_sec;   // 連線超時 (預設: 30s)
    int keepalive_interval_sec;   // keepalive 間隔 (預設: 60s)
} tcp_server_config_t;
```

## 8. 日誌與診斷 (Logging & Diagnostics)

### 日誌等級
```c
typedef enum {
    TCP_LOG_LEVEL_ERROR = 1,   // 僅錯誤
    TCP_LOG_LEVEL_WARN = 2,    // 警告 + 錯誤  
    TCP_LOG_LEVEL_INFO = 3,    // 資訊 + 警告 + 錯誤
    TCP_LOG_LEVEL_DEBUG = 4    // 所有日誌
} tcp_log_level_t;

// API 設定日誌等級
void tcp_set_log_level(tcp_log_level_t level);
```

### 診斷資訊
- **連線統計**: 當前連線數、累計連線數、錯誤計數
- **效能指標**: 平均延遲、吞吐量統計
- **狀態查詢**: `tcp_server_get_stats()` API

## 9. IPv4/IPv6 支援策略

### 分離處理設計
- **使用者選擇**: 創建 server 時指定 IPv4 或 IPv6，不可同時
- **地址解析**: 根據指定類型進行地址解析和綁定
- **Socket 管理**: IPv4 使用 AF_INET，IPv6 使用 AF_INET6

## 10. 邊界條件處理 (Edge Cases)

### 網路異常
- **半開連線**: 使用 SO_KEEPALIVE 檢測，超時後清理
- **RST 處理**: 立即觸發 `on_client_disconnected` 並清理資源
- **對端不讀**: 發送緩衝滿時返回 `TCP_ERROR_WRITE_BUFFER_FULL`

### 高負載情境
- **連線湧入**: 使用 accept() 限制，超過最大連線數時拒絕
- **記憶體不足**: 立即回報錯誤，不進行重試
- **執行緒池滿**: 事件暫存於佇列，滿時丟棄並記錄警告

### 競態條件
- **關閉競態**: client 關閉期間的 I/O 操作需妥善處理
- **回呼競態**: 確保同一 client 的回呼序列化執行
- **資源競態**: 使用適當的鎖機制保護共享資源

## 11. 效能與擴展性 (Performance & Scalability)

### 效能目標
- **最大連線數**: 1000 同時連線
- **延遲**: < 1ms (本機測試)
- **吞吐**: > 100MB/s (本機測試)
- **CPU 使用**: < 50% (1000 連線時)

### 擴展性設計
- **記憶體線性成長**: O(n) 其中 n = 連線數
- **事件處理**: O(1) 每個事件
- **查找效率**: 使用 hash table 管理 client，O(1) 查找

---

**注意**: 此設計遵循 avante.md 規格，具體實作細節可能根據開發過程中的發現進行調整。