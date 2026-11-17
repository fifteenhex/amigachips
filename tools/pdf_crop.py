import sys
import fitz
doc = fitz.open(sys.argv[1])
page = doc[int(sys.argv[2]) - 1]
x0, y0, x1, y1 = [float(v) for v in sys.argv[3].split(',')]
zoom = float(sys.argv[5]) if len(sys.argv) > 5 else 4.0
pix = page.get_pixmap(matrix=fitz.Matrix(zoom, zoom), clip=fitz.Rect(x0, y0, x1, y1))
pix.save(sys.argv[4])
print(sys.argv[4], pix.width, "x", pix.height)
