# 台積電小時線預測與模擬 K 線實驗

[台積電小時線](forecast_tsmc_hourly.py) 透過 yfinance 取得 2330.TW 最近 90 天的小時資料，整理開高低收、成交量與估算成交金額。程式以資料開頭的 300 根 K 線為輸入，預測緊接的 40 個歷史時點，並畫出前 80 根收盤價和模型預測。這張圖沒有計算預測準確率。

[模擬 K 線](forecast_synthetic_candles.py) 隨機產生 500 根五分鐘 K 線，使用前 400 根預測後續 50 根，方便在沒有行情資料時測試繪圖流程。

## 執行方式

在此目錄使用 Python 3.11 虛擬環境。以下指令適用於 Windows PowerShell。

```powershell
git clone https://github.com/shiyu-coder/Kronos.git
git -C Kronos checkout 67b630e67f6a18c9e9be918d9b4337c960db1e9a
python -m pip install -r Kronos/requirements.txt yfinance
$env:PYTHONPATH = (Resolve-Path ./Kronos).Path
python forecast_synthetic_candles.py
python forecast_tsmc_hourly.py
```

模型實作來自 [Kronos](https://github.com/shiyu-coder/Kronos)。首次執行會從 Hugging Face 下載 NeoQuasar/Kronos-small 和 NeoQuasar/Kronos-Tokenizer-base。此目錄只收錄呼叫模型、整理資料與繪圖的程式。
