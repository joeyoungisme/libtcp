# libtcp 架構設計文件

## 概覽

libtcp 是一個高性能的 C11 TCP 伺服器/客戶端函式庫，採用事件驅動的非阻塞 I/O 架構設計。本文檔詳細說明各元件的組成、相依性、功能責任及設計理念。

## 核心架構元件

### 1. TCP Server 組件

#### 1.1 主要元件組成
- **tcp_server_t**: 主要伺服器結構體
- **tcp_server_accept**: 連接接受處理器
- **tcp_server_io**: I/O 事件處理器
- **tcp_client_map**: 客戶端連接管理器
- **tcp_thread_pool**: 回調執行線程池

#### 1.2 Server 元件相依性
```
tcp_server_t
├── tcp_epoll (Linux epoll 事件管理)
├── tcp_client_map (客戶端連接映射)
├── tcp_thread_pool (回調執行緒池)
├── tcp_buffer (環形緩衝區)
├── tcp_socket_utils (Socket 工具函數)
└── tcp_logging (日誌系統)
```

#### 1.3 各元件功能責任

**tcp_server_accept.c**: 
- 處理新客戶端連接請求
- 執行 `accept()` 系統呼叫
- 設置新連接的 socket 參數
- 將新客戶端加入管理映射

**tcp_server_io.c**:
- 處理現有客戶端的 I/O 事件
- 管理 `EPOLLIN`、`EPOLLOUT` 事件
- 執行資料讀寫操作
- 處理連接斷開

### 2. TCP Client 組件

#### 2.1 主要元件組成
- **tcp_client_t**: 客戶端主結構體
- **tcp_client**: 連接管理和 I/O 處理
- **tcp_buffer**: 收發緩衝區管理

#### 2.2 Client 元件相依性
```
tcp_client_t
├── tcp_epoll (事件監控)
├── tcp_buffer (資料緩衝)
├── tcp_socket_utils (Socket 操作)
└── tcp_logging (日誌記錄)
```

### 3. 通用基礎設施元件

#### 3.1 tcp_epoll (事件驅動核心)
**功能責任**:
- 封裝 Linux `epoll_create1()`, `epoll_ctl()`, `epoll_wait()` 系統呼叫
- 提供邊緣觸發 (EPOLLET) 模式支援
- 管理檔案描述符的事件註冊和移除

**系統呼叫**:
```c
epoll_create1(EPOLL_CLOEXEC)  // 創建 epoll 實例
epoll_ctl(EPOLL_CTL_ADD)      // 添加監控的 fd
epoll_ctl(EPOLL_CTL_MOD)      // 修改監控事件
epoll_ctl(EPOLL_CTL_DEL)      // 移除監控
epoll_wait()                  // 等待事件發生
```

#### 3.2 tcp_thread_pool (線程池)
**功能責任**:
- 管理固定數量的工作線程
- 實現事件佇列 (Event Queue) 機制
- 將 I/O 線程與回調執行線程分離
- 提供線程安全的任務分發

**系統呼叫和 API**:
```c
pthread_create()        // 創建工作線程
pthread_mutex_lock()    // 佇列同步
pthread_cond_wait()     // 等待任務
pthread_cond_signal()   // 通知工作線程
```

#### 3.3 tcp_buffer (環形緩衝區)
**功能責任**:
- 實現高效的環形緩衝區
- 支援非阻塞讀寫操作
- 動態擴容機制
- 線程安全的緩衝區訪問

#### 3.4 tcp_client_map (客戶端映射)
**功能責任**:
- 使用 hash table 管理客戶端連接
- 提供 O(1) 客戶端查找效率
- 支援最大連接數限制
- 線程安全的連接管理

#### 3.5 tcp_socket_utils (Socket 工具)
**功能責任**:
- 封裝 socket 創建和配置
- 設置非阻塞模式
- IPv4/IPv6 雙棧支援
- Keep-alive 和 TCP_NODELAY 配置

**主要系統呼叫**:
```c
socket(AF_INET/AF_INET6)  // 創建 socket
bind()                    // 綁定地址
listen()                  // 開始監聽
accept4()                 // 接受連接 (原子性設置 CLOEXEC)
connect()                 // 建立連接
setsockopt()              // 設置 socket 選項
fcntl(O_NONBLOCK)         // 設置非阻塞模式
```

## 設計原則與優勢

### 1. 事件驅動架構
**設計理念**: 使用 Linux epoll 實現高效的事件驅動 I/O
- **優勢**: 單線程可處理大量併發連接，避免 C10K 問題
- **適用場景**: 高併發網路服務，WebSocket 伺服器，遊戲伺服器

### 2. 線程分離設計
**I/O 線程與回調線程分離**:
```
┌─────────────┐    ┌──────────────┐    ┌─────────────────┐
│ I/O Thread  │───▶│ Event Queue  │───▶│ Callback Thread │
│(epoll_wait) │    │              │    │ Pool            │
└─────────────┘    └──────────────┘    └─────────────────┘
```

**優勢**:
- I/O 線程不被回調函數阻塞
- 回調可以執行複雜業務邏輯
- 更好的響應性和吞吐量

### 3. 資源管理策略
- **RAII 風格**: 創建和銷毀函數對稱設計
- **引用計數**: 安全的客戶端連接生命週期管理  
- **內存池**: 減少頻繁的記憶體分配
- **優雅關閉**: 確保所有資源正確釋放

### 4. 錯誤處理機制
- **分層錯誤碼**: 從系統錯誤到應用層錯誤的轉換
- **回調通知**: 異步錯誤通過回調函數報告
- **錯誤恢復**: 單個連接錯誤不影響整個服務

## 適用場景

### 高併發場景
- **網路遊戲伺服器**: 處理大量玩家同時連線
- **聊天伺服器**: 即時訊息推送
- **IoT 資料收集**: 處理海量感測器資料

### 長連接場景
- **WebSocket 後端**: 維持持久連接
- **推送服務**: 實時通知系統
- **監控系統**: 持續資料傳輸

### 微服務架構
- **服務間通訊**: 高效的 RPC 通訊
- **負載均衡後端**: 處理代理轉發的請求
- **資料庫連接池**: 管理資料庫連接

## 系統呼叫詳細分析

### Server 端主要系統呼叫流程
```c
// 1. 服務初始化
socket(AF_INET, SOCK_STREAM, 0)        // 創建監聽 socket
setsockopt(SOL_SOCKET, SO_REUSEADDR)    // 設置地址重用
bind(sockfd, addr, addrlen)             // 綁定地址
listen(sockfd, backlog)                 // 開始監聽
epoll_create1(EPOLL_CLOEXEC)           // 創建 epoll 實例

// 2. 事件循環
epoll_wait(epoll_fd, events, maxevents, timeout)  // 等待事件
accept4(listen_fd, addr, addrlen, SOCK_CLOEXEC)   // 接受新連接
epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd)     // 添加客戶端到 epoll

// 3. I/O 處理  
recv(client_fd, buffer, size, MSG_DONTWAIT)       // 非阻塞接收
send(client_fd, buffer, size, MSG_DONTWAIT)       // 非阻塞發送
```

### Client 端主要系統呼叫流程
```c
// 1. 客戶端初始化
socket(AF_INET, SOCK_STREAM, 0)          // 創建 socket
fcntl(sockfd, F_SETFL, O_NONBLOCK)       // 設置非阻塞
epoll_create1(EPOLL_CLOEXEC)            // 創建 epoll

// 2. 連接建立
connect(sockfd, server_addr, addrlen)    // 非阻塞連接
epoll_ctl(epoll_fd, EPOLL_CTL_ADD, sockfd, EPOLLOUT)  // 監控連接完成

// 3. 資料傳輸
epoll_wait(epoll_fd, events, maxevents, timeout)  // 等待 I/O 事件
send(sockfd, data, len, MSG_DONTWAIT)             // 發送資料
recv(sockfd, buffer, size, MSG_DONTWAIT)          // 接收資料
```

## 性能特性

### 併發能力
- **連接數**: 支援 1000+ 併發連接
- **CPU 使用**: epoll 邊緣觸發模式，最小化系統呼叫
- **記憶體效率**: 環形緩衝區，減少記憶體碎片

### 延遲特性
- **I/O 延遲**: 非阻塞 I/O，微秒級響應
- **回調延遲**: 線程池隔離，毫秒級處理
- **連接建立**: 非同步連接，不阻塞主流程

## 配置與調優

### 關鍵配置參數
```c
typedef struct {
    int max_connections;           // 最大連接數
    int epoll_timeout_ms;         // epoll 超時時間
    int thread_pool_size;         // 線程池大小
    int rx_buffer_size;           // 接收緩衝區大小
    int tx_buffer_size;           // 發送緩衝區大小
} tcp_server_config_t;
```

### 性能調優建議
1. **線程池大小**: 根據 CPU 核心數設置 (通常為 CPU 核心數的 2-4 倍)
2. **緩衝區大小**: 根據業務資料包大小調整
3. **epoll 超時**: 平衡響應性和 CPU 使用率
4. **最大連接數**: 考慮記憶體限制和檔案描述符限制

## 總結

libtcp 採用現代化的事件驅動架構，通過精心設計的元件分離和系統呼叫優化，實現了高性能、高併發的網路通訊能力。其模組化設計使得各元件職責清晰，易於維護和擴展，特別適合需要處理大量併發連接的網路服務場景。