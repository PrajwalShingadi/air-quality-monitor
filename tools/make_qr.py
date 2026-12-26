"""
make_qr.py - make a printable QR sticker for the device (7 cm x 9 cm at 300 dpi)

pip install qrcode pillow
python make_qr.py https://yourname.github.io/air-quality-monitor/
Output: qr_sticker.png  (print on sticker paper, laminate or cover with clear tape)
"""
import sys

import qrcode
from PIL import Image, ImageDraw, ImageFont

url = sys.argv[1] if len(sys.argv) > 1 else "https://yourname.github.io/air-quality-monitor/"
W, H = 827, 1063                                   # 7 x 9 cm at 300 dpi


def font(size, bold=False):
    names = ["DejaVuSans-Bold.ttf", "arialbd.ttf"] if bold else ["DejaVuSans.ttf", "arial.ttf"]
    for n in names:
        try:
            return ImageFont.truetype(n, size)
        except OSError:
            pass
    return ImageFont.load_default(size=size)


qr = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_M, box_size=10, border=2)
qr.add_data(url)
qr.make(fit=True)
code = qr.make_image(fill_color="black", back_color="white").convert("RGB").resize((620, 620), Image.NEAREST)

card = Image.new("RGB", (W, H), "white")
d = ImageDraw.Draw(card)
d.rectangle([0, 0, W - 1, H - 1], outline="black", width=6)
d.text((W // 2, 70), "Is the air OK right now?", font=font(52, True), fill="black", anchor="mm")
card.paste(code, ((W - 620) // 2, 120))
d.text((W // 2, 790), "Scan for the live AQI,", font=font(40), fill="black", anchor="mm")
d.text((W // 2, 845), "health advice and a 6-hour forecast", font=font(40), fill="black", anchor="mm")
d.text((W // 2, 960), url.replace("https://", ""), font=font(26), fill="black", anchor="mm")
card.save("qr_sticker.png", dpi=(300, 300))
print("Saved qr_sticker.png for", url)
