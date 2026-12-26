#!/usr/bin/env python3
"""生成 resources/icons/focus.ico —— 输入法在系统输入指示器里的品牌图标。

为什么需要这个文件
------------------
Windows 11 任务栏那块输入法图标来自 **语言档案的 IconFile / IconIndex**
（对照微信输入法：`IconFile = wetype_tip.dll, IconIndex = 0`）。
档案里没有 IconFile 时，系统只能退回去画语言简称，于是显示「简体」。
所以这个 .ico 不是装饰，是「让系统别再写简体」的唯一手段。

设计：绿底圆角方块 + 白色「专」，与微信输入法的观感对齐。
多尺寸打包，16px 也保证单字可辨。

用法：python scripts/make_icon.py
"""

from PIL import Image, ImageDraw, ImageFont

GREEN = (7, 193, 96, 255)   # #07C160
WHITE = (255, 255, 255, 255)
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
FONT_CANDIDATES = [
    r"C:\Windows\Fonts\msyhbd.ttc",
    r"C:\Windows\Fonts\msyh.ttc",
    r"C:\Windows\Fonts\simhei.ttf",
]


def load_font(px: int) -> ImageFont.FreeTypeFont:
    for path in FONT_CANDIDATES:
        try:
            return ImageFont.truetype(path, px)
        except OSError:
            continue
    raise RuntimeError("找不到可用的中文字体")


def render(size: int) -> Image.Image:
    # 4x 超采样再缩下来，16px 也不会糊成一团。
    scale = 4
    big = size * scale
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    margin = max(scale, int(big * 0.02))
    radius = int(big * 0.24)
    draw.rounded_rectangle(
        [margin, margin, big - margin - 1, big - margin - 1],
        radius=radius,
        fill=GREEN,
    )

    # 字号按「视觉高度」定：汉字 em 框比字形高，0.62 大约是满格。
    font = load_font(int(big * 0.62))
    left, top, right, bottom = draw.textbbox((0, 0), "专", font=font)
    draw.text(
        ((big - (right - left)) / 2 - left, (big - (bottom - top)) / 2 - top),
        "专",
        font=font,
        fill=WHITE,
    )
    return img.resize((size, size), Image.LANCZOS)


def main() -> None:
    frames = [render(s) for s in SIZES]
    out = "resources/icons/focus.ico"
    frames[-1].save(out, format="ICO", sizes=[(s, s) for s in SIZES])
    print(f"wrote {out} sizes={SIZES}")


if __name__ == "__main__":
    main()
