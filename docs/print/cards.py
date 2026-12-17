"""Run with Python, qrcode and reportlab. Pass the output directory as an argument."""
from pathlib import Path
import sys
import qrcode
from reportlab.lib.pagesizes import A4
from reportlab.pdfgen.canvas import Canvas

url = "http://192.168.4.1/"
qr = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_Q, border=4)
qr.add_data(url)
matrix = qr.get_matrix()
w, h = (n / 2 for n in A4)
out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)

def card(c, x, y):
    c.saveState()
    c.setDash()
    c.translate(x, y)
    c.setFillGray(0)
    c.setStrokeGray(0)
    def line(top, text, size=10, bold=False, left=23):
        font = 'Helvetica-Bold' if bold else 'Helvetica'
        assert left + c.stringWidth(text, font, size) < w - 18, text
        c.setFont(font, size)
        c.drawString(left, h-top, text)
    line(35, "3DGo   /   HID BRIDGE", 10, True)
    line(60, "Quick setup", 22, True)
    c.setLineWidth(1)
    c.line(23, h-71, w-23, h-71)
    line(91, "1   Join the bridge Wi-Fi", 13, True)
    line(108, "Power on. When the light flashes red, join")
    line(122, "the network below. Stay connected even if")
    line(136, "your phone says there is no internet.")
    line(158, "Network     3DGo-HID-", 11, True)
    line(182, "Password", 11, True)
    c.setLineWidth(.55)
    c.line(147,h-160,w-23,h-160)
    c.line(84,h-184,w-23,h-184)
    line(219, "2   Scan to set up", 13, True)
    line(237, "Scan with your camera")
    line(251, "or open this address")
    line(269, url, 10.5, True)
    c.linkURL(url,(22,h-274,137,h-257),relative=1)
    cell = 95 / len(matrix)
    for i,row in enumerate(matrix):
        for j,on in enumerate(row):
            if on:
                c.rect(w-110+j*cell,h-194-(i+1)*cell,cell+.03,cell+.03,fill=1,stroke=0)
    c.linkURL(url,(w-110,h-289,w-15,h-194),relative=1)
    line(305, "3   Connect to your Wi-Fi", 13, True)
    line(322, "Enter your 2.4 GHz Wi-Fi name and password.")
    line(336, "Choose your device. Copy the private access")
    line(350, "token, then tap Save and restart. When the")
    line(364, "light turns green, rejoin your home Wi-Fi.")
    c.line(23,h-377,w-23,h-377)
    line(394, 'Guide & AI skill   /   3dgo.co.nz/esp32/  >  HID Bridge', 10, True)
    c.linkURL("https://3dgo.co.nz/products/esp32-s3-usb-hid-bridge-kit/",(22,h-400,w-20,h-380),relative=1)
    c.restoreState()

for count, name in [(4,'a4'),(1,'single')]:
    c = Canvas(str(out / f'3dgo-hid-quick-start-{name}.pdf'), pagesize=A4 if count==4 else (w,h), invariant=1)
    c.setTitle('3DGo HID Bridge | Quick setup')
    if count == 4:
        c.setStrokeGray(0)
        c.setDash(2,5)
        c.setLineWidth(.35)
        c.line(w,12,w,2*h-12)
        c.line(12,h,2*w-12,h)
    for i in range(count):
        card(c,(i%2)*w,(i//2)*h)
    c.showPage()
    c.save()
