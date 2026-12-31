# Computer Science Projects

這裡收錄九組程式設計專案。每個資料夾可獨立使用，以下指令都從該專案目錄執行。

| 專案 | 實作重點 | 開始使用 |
| --- | --- | --- |
| [台積電股價預測實驗](kronos-stock-forecast/) | 使用 Kronos 與 yfinance，從 300 根小時 K 線預測後續 40 根 | [環境設定與資料說明](kronos-stock-forecast/README.md) |
| [台股模擬交易台](taiwan-stock-simulator/) | JavaScript、Node.js、行情顯示與模擬下單 | 執行 `node market_server.js`，開啟 http://localhost:3000 |
| [檔案同步](sftp-file-sync/) | C++17、目錄事件監聽、SFTP | 安裝 pkg-config 和 libssh2 ≥ 1.11.1，執行 `make`。Linux 端監聽工具用 `make server` 建置 |
| [平行數值排序](parallel-merge-sort/) | C11、POSIX threads、同步屏障 | Linux 下執行 `make`、`make test`，效能測試用 `make bench`，測試需要 Python 3 |
| [網站離線下載器](offline-website-downloader/) | Winsock、HTTP、遞迴下載 | Windows 用 `g++ download_website.cpp -std=c++17 -o downloader.exe -lws2_32` 編譯。請只下載獲准保存的內容 |
| [TCP 雙向通訊](tcp-chat/) | C、Socket、用戶端與伺服器輪流傳訊 | Linux 下執行 `gcc chat_server.c -o server` 與 `gcc chat_client.c -o client`，分兩個終端機依序啟動，伺服器先發言，輸入 EXIT 結束 |
| [C++ 程式設計與資料結構](cpp-data-structures/) | 動態記憶體、字串排序、陣列類別、循環鏈結串列 | 每個檔案都有自己的 main，請單獨編譯 |
| [音訊取樣實驗](audio-sampling-analysis/) | WAV 波形生成、取樣頻率與圖形分析 | `python -m pip install numpy matplotlib` 後執行 `python analyze_audio_sampling.py` |
| [YUV 色度取樣](yuv-chroma-subsampling/) | RGB 轉換、色度取樣與影像重建 | `python -m pip install numpy Pillow`，備妥影像後執行 `python yuv_chroma_subsampling.py` |

## 試跑多項式乘法

在 cpp-data-structures 目錄執行 `g++ -std=c++17 multiply_polynomials.cpp -o poly`，再啟動 `./poly`。下列輸入分別代表 2x + 1 和 x − 3。每個多項式先輸入項數，再逐項輸入係數與指數。

```text
2
2 1
1 0
2
1 1
-3 0
```

預期乘積為 2x² − 5x − 3。程式也會顯示乘法耗時。

## 執行前準備

- 檔案同步的預設連線為 student@localhost。請用 `--host` 和 `--user` 指定測試環境，先以備份資料夾測試同步行為。
- YUV 實驗需自行放入 512 × 512、R/G/B 三平面依序排列的 `lena.raw` 與 `baboon.raw`。可另放入 flower.jpg 和 cat.jpg，結果寫入 output 目錄。
- 此處保留原始碼與排序測試資料，省略課程報告、原始媒體、下載結果與編譯檔。
