# A. 專案概觀（Overview）

專案名稱：libtcp

目標：提供易用的 C 函式庫，實作 TCP server/client，並附一個 tester（example）示範 API 使用方式。

平台/OS：Linux（user space）

網路協定：IPv4/IPv6 都要支援

語言：C（C99/C11，依情況擇一，但要統一）

編譯：Makefile，產出 libtcp.a，tester 連結該靜態庫

B. 可交付成果（Deliverables）

libtcp.a + 對應的 public headers（僅必要 API 暴露）

Makefile（支援 build/clean，能在空環境一鍵編譯通過）

tester 可執行檔：展示 server/client 的基本連線、收送、錯誤處理與關閉指定 client

README.md：安裝/編譯/最小使用流程與常見問題

DESIGN.md：I/O 與併發模型、回呼設計、錯誤模型、資源生命週期、邊界條件

注意：先產 DESIGN.md 與問題澄清，再產出 headers 與實作，最後產出 tester 與 Makefile。

C. API 表面（僅描述，不給程式碼）

Server 核心能力：

查詢目前連線中的 client 數量

註冊回呼：on_client_connected / on_client_disconnected（帶入含 client 資訊的 struct）

註冊回呼：on_data_received（帶入收包資料、client 身分）

提供 send / close 指定 client 之 API

註冊回呼：on_error（錯誤通知；能辨識錯誤分類）

Client 核心能力：

連線到指定 server（IPv4/IPv6）

註冊回呼處理收/送/錯誤

回呼契約（Contract）：

非阻塞原則：回呼不得長時間阻塞。如需長工，使用者應自建工作佇列。

執行緒安全約定：明確說明回呼在哪個執行緒被呼叫、可重入性、使用者需否加鎖。

錯誤模型（Error Model）：

定義錯誤碼與分類（網路中斷、解析失敗、寫入緩衝滿、系統資源不足、用戶 API 誤用等）

錯誤上報路徑：回呼 + 同步返回值

資源管理（Resource Lifecycle）：

啟動/停止 server 與 client、socket/epoll/執行緒的建立與釋放時機

使用者所有權：哪裡要 free、哪裡不可保留指標、資料有效期

併發與 I/O 模型：

選用（例如）epoll + 非阻塞 socket，單執行緒事件迴圈或「I/O 執行緒 + 使用者回呼執行緒池」的策略（擇一，於 DESIGN.md 明確）

效能/可擴充性（Performance & Scalability）：

目標連線數與吞吐預期、可調參數（接收緩衝、送出佇列長度、epoll 超時等）

記錄與診斷（Logging & Diagnostics）：

必須提供可切換的 log level，支援在 tester 中快速觀察事件流

相容性與限制（Constraints/Non-goals）：

暫不支援 TLS/加密（或若支援，另外說明）

暫不支援黏包分段重組策略以外的高階協定（例如 framing 規範，若要支援請明列）

D. 邊界條件與情境（Edge Cases）

半開連線、RST/FIN 行為、對端不讀導致 send 滿、Nagle/延遲 ACK 對吞吐的影響

多 client 同時斷線、瞬間大量連線湧入（thundering herd）

IPv6-only、IPv4-only 與雙棧行為

E. 測試與驗收（Testing & Acceptance）

驗收標準（Acceptance Criteria）（務必量化）：

tester 能在本機啟動 server，N 個 client 連線互送資料，能關閉指定 client，並正確觸發回呼

任意拔掉網路或 kill client，server 能回報正確錯誤並維持穩定

make 能在潔淨環境（Ubuntu 常見版本）一鍵完成編譯

測試策略：

功能測試（連線/收送/關閉/錯誤）

壓力測試（例如 100–1,000 連線、短報文/長報文）

邊界測試（空包、極大包、連續斷線重連）

F. 檔案/目錄結構（File Layout）

include/：公開 headers

src/：實作

tests/ 或 examples/：tester（示範 API）

Makefile、README.md、DESIGN.md

G. 開發流程要求（Workflow Rules）

順序：先讀 avante.md → 列澄清問題 → 產 DESIGN.md → 產 headers → 實作 → Makefile → tester → 調整

每一步都先產出短計劃與清單（TODO/風險/回退方案），避免一次吐巨大變更

任何未明確規格不得自行發明，需提出選項（含利弊）再決策

H. 風格與品質（Style & Quality）

命名與註解清楚、一致

公開 API 穩定後才允許破壞性修改

所有公開函式與回呼參數必須文件化（用途、生命週期、執行緒語義、錯誤碼）
