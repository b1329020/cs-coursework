import pandas as pd
import numpy as np
import yfinance as yf
import matplotlib.pyplot as plt
from model import Kronos, KronosTokenizer, KronosPredictor

print("【1/5】載入 Kronos 模型與 Tokenizer...")
tokenizer = KronosTokenizer.from_pretrained("NeoQuasar/Kronos-Tokenizer-base")
model = Kronos.from_pretrained("NeoQuasar/Kronos-small")
predictor = KronosPredictor(model, tokenizer, max_context=512)

# 【2/5】用 yfinance 下載真實股票資料
# 範例：台積電台股代號為 "2330.TW"（美股可改為 "AAPL" 或 "TSLA"）
ticker_symbol = "2330.TW"
print(f"【2/5】正在從 Yahoo Finance 下載 {ticker_symbol} 歷史資料...")

# 下載最近 90 天的 1 小時線資料（interval 可選 '1m', '5m', '1h', '1d' 等）
df = yf.download(ticker_symbol, period="90d", interval="1h")

# 檢查並處理 yfinance 可能產生的 MultiIndex 欄位結構
if isinstance(df.columns, pd.MultiIndex):
    df.columns = df.columns.get_level_values(0)

df = df.reset_index()

# 將欄位名稱對應轉換成 Kronos 所需的 6 個關鍵欄位與時間欄位
df = df.rename(columns={
    'Datetime': 'timestamps',
    'Date': 'timestamps',
    'Open': 'open',
    'High': 'high',
    'Low': 'low',
    'Close': 'close',
    'Volume': 'volume'
})

df['timestamps'] = pd.to_datetime(df['timestamps'])

# 若無成交金額 (amount)，用收盤價乘上成交量自動補算
if 'amount' not in df.columns:
    df['amount'] = df['close'] * df['volume']

# 確保資料乾淨且按照時間排序
df = df.dropna(subset=['open', 'high', 'low', 'close', 'volume']).sort_values('timestamps').reset_index(drop=True)

# 設定回測與預測長度
lookback = 300  # 使用前 300 根 K 線作為歷史依據
pred_len = 40   # 預測未來 40 根 K 線

if len(df) < lookback + pred_len:
    print(f"錯誤：下載到的資料筆數 ({len(df)}) 小於要求的 總筆數 ({lookback + pred_len})，請把 period拉長或改用更短的時間週期！")
    exit()

# 切割歷史資料
feature_cols = ['open', 'high', 'low', 'close', 'volume', 'amount']
x_df = df.loc[:lookback-1, feature_cols]
x_timestamp = df.loc[:lookback-1, 'timestamps']
y_timestamp = df.loc[lookback:lookback+pred_len-1, 'timestamps']

print("【3/5】正在呼叫 Kronos 模型進行未來走勢預測...")
pred_result = predictor.predict(
    df=x_df,
    x_timestamp=x_timestamp,
    y_timestamp=y_timestamp,
    pred_len=pred_len
)

print("【4/5】正在繪製預測圖表...")
plt.figure(figsize=(14, 7))

# 畫出真實歷史收盤價（最近 80 筆）
history_subset = df.loc[lookback-80:lookback-1]
plt.plot(
    history_subset['timestamps'],
    history_subset['close'],
    label=f'{ticker_symbol} Historical Close',
    color='#1f77b4',
    linewidth=2
)

# 畫出 Kronos 預測收盤價
plt.plot(
    pred_result.index,
    pred_result['close'],
    label='Kronos Predicted Close',
    color='#ff7f0e',
    linestyle='--',
    linewidth=2
)

plt.title(f'Kronos Prediction for {ticker_symbol}', fontsize=16, fontweight='bold')
plt.xlabel('Timestamp', fontsize=12)
plt.ylabel('Price', fontsize=12)
plt.legend(fontsize=12)
plt.grid(True, linestyle=':', alpha=0.6)
plt.xticks(rotation=30)
plt.tight_layout()

print("【5/5】預測完成，圖表視窗即將彈出！")
plt.show()
