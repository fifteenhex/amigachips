import sys, json
import fitz
doc = fitz.open(sys.argv[1])
page = doc[int(sys.argv[2]) - 1]
words = [(round(w[0], 1), round(w[1], 1), round(w[2], 1), round(w[3], 1), w[4])
         for w in page.get_text("words")]
json.dump(words, open(sys.argv[3], "w"))
print(len(words), "words", page.rect)
