import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from model import Kronos, KronosTokenizer, KronosPredictor

print("【1/4】載入 Kronos 模型與 Tokenizer...")
tokenizer = KronosTokenizer.from_pretrained("NeoQuasar/Kronos-Tokenizer-base")
model = Kronos.from_pretrained("NeoQuasar/Kronos-small")
predictor = KronosPredictor(model, tokenizer, max_context=512)

print("【2/4】準備模擬 K 線行情數據...")
data = {
    'timestamps': pd.date_range(start='2026-11-01 09:00:00', periods=500, freq='5min'),
    'open': np.linspace(100, 150, 500) + np.random.normal(0, 0.5, 500),
    'high': np.linspace(101, 151, 500) + np.random.normal(0, 0.5, 500),
    'low': np.linspace(99, 149, 500) + np.random.normal(0, 0.5, 500),
    'close': np.linspace(100.5, 150.5, 500) + np.random.normal(0, 0.5, 500),
    'volume': [10000 + int(np.random.randint(-2000, 2000)) for _ in range(500)],
    'amount': [1000000 + int(np.random.randint(-200000, 200000)) for _ in range(500)]
}
df = pd.DataFrame(data)
df['timestamps'] = pd.to_datetime(df['timestamps'])

lookback = 400
pred_len = 50

feature_cols = ['open', 'high', 'low', 'close', 'volume', 'amount']
x_df = df.loc[:lookback-1, feature_cols]
x_timestamp = df.loc[:lookback-1, 'timestamps']
y_timestamp = df.loc[lookback:lookback+pred_len-1, 'timestamps']

print("【3/4】正在呼叫 Kronos 模型進行未來走勢預測...")
pred_result = predictor.predict(
    df=x_df,
    x_timestamp=x_timestamp,
    y_timestamp=y_timestamp,
    pred_len=pred_len
)

print("【4/4】正在繪製預測圖表...")

# 開始使用 Matplotlib 進行視覺化
plt.figure(figsize=(14, 7))

# 1. 為了讓圖面乾淨，我們只畫出最近 100 筆的歷史收盤價
history_subset = df.loc[lookback-100:lookback-1]
plt.plot(
    history_subset['timestamps'],
    history_subset['close'],
    label='Historical Close (歷史收盤價)',
    color='#1f77b4',
    linewidth=2
)

# 2. 繪製模型的預測收盤價（使用虛線區隔）
plt.plot(
    pred_result.index,
    pred_result['close'],
    label='Predicted Close (Kronos 預測走勢)',
    color='#ff7f0e',
    linestyle='--',
    linewidth=2
)

# 圖表裝飾與排版
plt.title('Kronos Financial Time-Series Prediction Chart', fontsize=16, fontweight='bold')
plt.xlabel('Timestamp (時間)', fontsize=12)
plt.ylabel('Price (價格)', fontsize=12)
plt.legend(fontsize=12)
plt.grid(True, linestyle=':', alpha=0.6)
plt.xticks(rotation=30)
plt.tight_layout()

print("🎉 圖表繪製完成，即將跳出視窗！")
plt.show()
