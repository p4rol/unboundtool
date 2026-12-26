# Copyright (c) 2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# A terminal transcript as an SVG picture of a terminal window, for the
# README.  Lines that start with "$ " are commands; the rest is output.
# The text is plain ASCII and the font monospace, so columns stay aligned.
# The same input always gives the same bytes.
#
#   awk -v title=TITLE -f tools/term_svg.awk transcript > picture.svg

function esc(s) {
	gsub(/&/, "\\&amp;", s)
	gsub(/</, "\\&lt;", s)
	gsub(/>/, "\\&gt;", s)
	gsub(/"/, "\\&quot;", s)
	return s
}

{
	sub(/\r$/, "")
	gsub(/\t/, "        ")
	line[++n] = $0
	if (length($0) > widest)
		widest = length($0)
}

END {
	size = 14		# font size in pixels
	cw = 8.4		# width of one character at that size
	lh = 20			# line height
	pad = 16
	bar = 32		# title bar
	w = int(pad * 2 + widest * cw + 0.5)
	if (w < 480)
		w = 480
	h = bar + pad + n * lh + pad - 4

	printf "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" " \
	    "height=\"%d\" viewBox=\"0 0 %d %d\" role=\"img\" " \
	    "aria-label=\"%s\">\n", w, h, w, h, esc(title)
	printf "<title>%s</title>\n", esc(title)
	printf "<rect width=\"%d\" height=\"%d\" rx=\"8\" fill=\"#1e1e1e\"/>\n",
	    w, h
	printf "<rect width=\"%d\" height=\"%d\" rx=\"8\" fill=\"#323232\"/>\n",
	    w, bar
	# Square corners where the title bar meets the text.
	printf "<rect y=\"%d\" width=\"%d\" height=\"8\" fill=\"#323232\"/>\n",
	    bar - 8, w
	printf "<circle cx=\"20\" cy=\"16\" r=\"6\" fill=\"#ff5f57\"/>\n"
	printf "<circle cx=\"40\" cy=\"16\" r=\"6\" fill=\"#febc2e\"/>\n"
	printf "<circle cx=\"60\" cy=\"16\" r=\"6\" fill=\"#28c840\"/>\n"
	printf "<text x=\"%d\" y=\"21\" fill=\"#a0a0a0\" " \
	    "font-family=\"sans-serif\" font-size=\"13\" " \
	    "text-anchor=\"middle\">%s</text>\n", w / 2, esc(title)
	printf "<g font-family=\"ui-monospace, SFMono-Regular, Menlo, " \
	    "Consolas, 'DejaVu Sans Mono', monospace\" font-size=\"%d\" " \
	    "fill=\"#d4d4d4\" xml:space=\"preserve\">\n", size
	for (i = 1; i <= n; i++) {
		y = bar + pad + (i - 1) * lh + size
		if (line[i] == "")
			continue
		if (substr(line[i], 1, 2) == "$ ")
			printf "<text x=\"%d\" y=\"%d\"><tspan fill=\"#5fd75f\">" \
			    "$</tspan> <tspan fill=\"#ffffff\" " \
			    "font-weight=\"bold\">%s</tspan></text>\n",
			    pad, y, esc(substr(line[i], 3))
		else
			printf "<text x=\"%d\" y=\"%d\">%s</text>\n", pad, y,
			    esc(line[i])
	}
	printf "</g>\n</svg>\n"
}
