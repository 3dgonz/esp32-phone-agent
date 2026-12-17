"""Run with Python, qrcode and reportlab. Pass the output directory as an argument."""
from pathlib import Path
import sys
import qrcode
from reportlab.lib.pagesizes import A4
from reportlab.pdfgen.canvas import Canvas

url = "https://hid.3dgo.co.nz/"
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
    line(94, "1   Connect COM to your computer", 13, True)
    line(113, "Use the included data cable. Leave the port", 11)
    line(128, "marked USB free for now. Open Codex or", 11)
    line(143, "Claude Code on your computer.", 11)
    line(182, "2   Get the skill", 13, True)
    line(203, "Open on your computer", 10)
    line(222, "hid.3dgo.co.nz", 14, True)
    line(242, "Copy the setup prompt", 10)
    line(256, "and paste it into your", 10)
    line(270, "agent to install the skill.", 10)
    c.linkURL(url,(22,h-227,137,h-206),relative=1)
    cell = 95 / len(matrix)
    for i,row in enumerate(matrix):
        for j,on in enumerate(row):
            if on:
                c.rect(w-110+j*cell,h-178-(i+1)*cell,cell+.03,cell+.03,fill=1,stroke=0)
    c.linkURL(url,(w-110,h-273,w-15,h-178),relative=1)
    line(299, "3   Finish in the local window", 13, True)
    line(319, "Enter your 2.4 GHz Wi-Fi details and select", 11)
    line(334, "your device. Once verified, connect USB to", 11)
    line(349, "the device. When it supplies power, unplug", 11)
    line(364, "COM. Keep your password out of chat.", 11)
    c.setLineWidth(.55)
    c.line(23,h-377,w-23,h-377)
    line(394, 'Video & full guide   /   hid.3dgo.co.nz', 10, True)
    c.linkURL("https://hid.3dgo.co.nz/",(22,h-400,w-20,h-380),relative=1)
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
