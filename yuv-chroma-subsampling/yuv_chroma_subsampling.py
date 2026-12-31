from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

# 輸入圖片規格
WIDTH = 512
HEIGHT = 512
BASE = Path(__file__).resolve().parent
OUTPUT = BASE / "output"

# 至少再放兩張 JPG 或 PNG 到程式資料夾，並在這裡填入檔名
EXTRA_IMAGES = [
    BASE / "flower.jpg",
    BASE / "cat.jpg",
]


def to_uint8(values):
    """四捨五入並把每個值限制在 0 到 255。"""
    return np.clip(np.rint(values), 0, 255).astype(np.uint8)


def save_gray_png(path, values):
    """把一個通道存成方便查看的灰階 PNG。"""
    Image.fromarray(to_uint8(values)).save(path)



def run_subsampling_experiments(name, rgb, Y, U, V):
    """Compare three chroma resolutions while keeping Y unchanged."""
    experiment_folder = OUTPUT / "subsampling_experiment" / name
    experiment_folder.mkdir(parents=True, exist_ok=True)

    # Include the original plus each tested U/V resolution in one comparison.
    panels = [("Original", rgb)]

    for resolution in (256, 128, 64):
        block = WIDTH // resolution

        # Average each block: 512x512 -> resolution x resolution.
        U_small = U.reshape(
            resolution, block, resolution, block
        ).mean(axis=(1, 3))
        V_small = V.reshape(
            resolution, block, resolution, block
        ).mean(axis=(1, 3))

        # Nearest-neighbor enlargement back to 512x512.
        U_up = np.repeat(np.repeat(U_small, block, axis=0), block, axis=1)
        V_up = np.repeat(np.repeat(V_small, block, axis=0), block, axis=1)

        # Rebuild RGB with the unchanged full-resolution Y plane.
        R2 = Y - 0.00093 * (U_up - 128) + 1.401687 * (V_up - 128)
        G2 = Y - 0.3437 * (U_up - 128) - 0.71417 * (V_up - 128)
        B2 = Y + 1.77216 * (U_up - 128) + 0.00099 * (V_up - 128)
        reconstructed = np.stack(
            [to_uint8(R2), to_uint8(G2), to_uint8(B2)], axis=2
        )

        out_path = experiment_folder / f"{name}_UV_{resolution}x{resolution}.png"
        Image.fromarray(reconstructed).save(out_path)
        panels.append((f"U/V {resolution}x{resolution}", reconstructed))

    # Save a single 2x2 figure for an easy visual demo and report comparison.
    label_height = 34
    comparison = Image.new(
        "RGB", (WIDTH * 2, (HEIGHT + label_height) * 2), "white"
    )
    draw = ImageDraw.Draw(comparison)
    for index, (label, pixels) in enumerate(panels):
        column = index % 2
        row = index // 2
        x = column * WIDTH
        y = row * (HEIGHT + label_height)
        comparison.paste(Image.fromarray(pixels), (x, y + label_height))
        draw.text((x + 8, y + 8), label, fill="black")

    comparison.save(experiment_folder / f"{name}_comparison.png")
    print(f"{name} 子取樣比較圖已存到：{experiment_folder}")


def load_sequential_rgb_raw(path):
    """讀取 Sequential RAW：整張 R，接著整張 G，再整張 B。"""
    data = np.fromfile(path, dtype=np.uint8)
    expected_bytes = WIDTH * HEIGHT * 3

    if data.size != expected_bytes:
        raise ValueError(
            f"{path.name} 大小不符：預期 {expected_bytes} bytes，"
            f"實際 {data.size} bytes"
        )

    # 依序切出 R、G、B 三個 512×512 平面，再組成彩色圖片
    R = data[0:HEIGHT * WIDTH].reshape(HEIGHT, WIDTH)
    G = data[HEIGHT * WIDTH:2 * HEIGHT * WIDTH].reshape(HEIGHT, WIDTH)
    B = data[2 * HEIGHT * WIDTH:3 * HEIGHT * WIDTH].reshape(HEIGHT, WIDTH)

    return np.stack([R, G, B], axis=2)


def process_image(name, rgb):
    """轉換 YUV、對 U/V 降採樣，再重建 RGB 並輸出結果。"""
    folder = OUTPUT / name
    folder.mkdir(parents=True, exist_ok=True)

    # 拆出 R、G、B，轉成小數方便矩陣運算
    R = rgb[:, :, 0].astype(np.float64)
    G = rgb[:, :, 1].astype(np.float64)
    B = rgb[:, :, 2].astype(np.float64)

    # 投影片給的 RGB -> YUV 公式
    Y = 0.299 * R + 0.587 * G + 0.114 * B
    U = -0.169 * R - 0.331 * G + 0.500 * B + 128
    V = 0.500 * R - 0.419 * G - 0.081 * B + 128

    # 額外實驗：固定 Y，比較不同 U/V 解析度
    run_subsampling_experiments(name, rgb, Y, U, V)

    # 每個 2×2 區塊取平均：512×512 -> 256×256
    U_prime = U.reshape(256, 2, 256, 2).mean(axis=(1, 3))
    V_prime = V.reshape(256, 2, 256, 2).mean(axis=(1, 3))

    # 最近鄰放大：每個值複製成 2×2 區塊，回到 512×512
    U_up = np.repeat(np.repeat(U_prime, 2, axis=0), 2, axis=1)
    V_up = np.repeat(np.repeat(V_prime, 2, axis=0), 2, axis=1)

    # 投影片給的 YUV -> RGB 公式
    R2 = Y - 0.00093 * (U_up - 128) + 1.401687 * (V_up - 128)
    G2 = Y - 0.3437 * (U_up - 128) - 0.71417 * (V_up - 128)
    B2 = Y + 1.77216 * (U_up - 128) + 0.00099 * (V_up - 128)

    reconstructed = np.stack(
        [to_uint8(R2), to_uint8(G2), to_uint8(B2)],
        axis=2
    )

    # 存原圖和重建圖
    Image.fromarray(rgb).save(folder / f"{name}_original.png")
    Image.fromarray(reconstructed).save(folder / f"{name}_reconstructed.png")

    # 投影片指定的 8 張通道圖
    channels = {
        "R": R,
        "G": G,
        "B": B,
        "Y": Y,
        "U": U,
        "V": V,
        "U_prime": U_prime,
        "V_prime": V_prime,
    }

    for channel_name, values in channels.items():
        save_gray_png(folder / f"{name}_{channel_name}.png", values)

    # RAW Data Format 文件提到的數值檔：
    # R、G、B、Y 存 8 位元灰階 RAW
    for channel_name, values in {"R": R, "G": G, "B": B, "Y": Y}.items():
        to_uint8(values).tofile(folder / f"{name}_{channel_name}.raw")

    # U、V 存成每行一個、保留三位小數的文字檔
    np.savetxt(folder / f"{name}_U.txt", U.reshape(-1), fmt="%.3f")
    np.savetxt(folder / f"{name}_V.txt", V.reshape(-1), fmt="%.3f")

    # 額外保留 256×256 的 U'、V' 灰階 RAW
    to_uint8(U_prime).tofile(folder / f"{name}_U_prime.raw")
    to_uint8(V_prime).tofile(folder / f"{name}_V_prime.raw")

    print(f"{name} 完成，結果在：{folder}")


# 處理指定的兩張 Sequential RGB RAW
OUTPUT.mkdir(parents=True, exist_ok=True)

for name in ["lena", "baboon"]:
    rgb = load_sequential_rgb_raw(BASE / f"{name}.raw")
    process_image(name, rgb)

# 處理你補充的圖片；程式會將圖片調整為 512×512
for image_path in EXTRA_IMAGES:
    if image_path.exists():
        with Image.open(image_path) as image:
            rgb = np.array(
                image.convert("RGB").resize((WIDTH, HEIGHT))
            )
        process_image(image_path.stem, rgb)
    else:
        print(f"額外圖片尚未放入，略過：{image_path.name}")