import sys, subprocess

PDF = r"D:\Projects\STM32F4-main\l4-board-io-24\docs\hardware-reference\l4-board-io-24\datasheets\tic10024-q1.pdf"
OUT = r"D:\Projects\STM32F4-main\l4-board-io-24\docs\hardware-reference\l4-board-io-24\datasheets\tic10024-q1.txt"

def try_import(mod, pip_name=None):
    try:
        return __import__(mod)
    except ImportError:
        subprocess.run([sys.executable, "-m", "pip", "install", "--quiet", pip_name or mod])
        try:
            return __import__(mod)
        except ImportError:
            return None

text = None

pypdf = try_import("pypdf")
if pypdf:
    try:
        r = pypdf.PdfReader(PDF)
        text = "\n".join((p.extract_text() or "") for p in r.pages)
    except Exception as e:
        print("pypdf failed:", e)

if not text:
    pdfminer = try_import("pdfminer", "pdfminer.six")
    if pdfminer:
        try:
            from pdfminer.high_level import extract_text
            text = extract_text(PDF)
        except Exception as e:
            print("pdfminer failed:", e)

if text:
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(text)
    print("WROTE", OUT, "chars=", len(text))
else:
    print("NO TEXT EXTRACTED")
