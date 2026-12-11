# ===========================================================================
#  Makefile — convenience wrapper around build.sh and the code verification.
#
#  make build-book  typeset the colour interior PDF and the EPUB
#  make build-pdf   typeset the colour interior PDF
#  make pdf         same as build-pdf
#  make mono        black-ink interior
#  make epub        reflowable EPUB
#  make cover       KDP cover artwork
#  make check       validate the interior against KDP rules
#  make book-one    Book One: both interiors, cover, EPUB, checks
#  make book-two    Book Two: both interiors, cover, EPUB, checks
#  make books       both split editions
#  make catalogue   regenerate chapters, appendices, and contents.txt
#  make verify-code compile and run the host-side C++20 tests
#  make audit       check chapter length, structure, and solutions coverage
#  make listings    check production listings are copied from compiled files
#  make solutions   merge the staging solutions into Appendix C
#  make check-links scan Markdown for broken local links
#  make clean       remove generated files
# ===========================================================================
SHELL := /bin/bash
.PHONY: all build-book build-pdf pdf color mono epub cover check book-one book-two books catalogue verify-code audit listings solutions check-links clean help

all: build-book

build-book: pdf epub

build-pdf:
	./build.sh pdf

pdf:
	./build.sh pdf

color:
	./build.sh pdf --mode color

mono:
	./build.sh pdf --mode mono

epub:
	./build.sh epub

cover:
	./build.sh cover

check:
	./build.sh check

book-one:
	./build.sh all --book one

book-two:
	./build.sh all --book two

books: book-one book-two

catalogue:
	python3 scripts/scaffold_chapters.py

verify-code:
	cmake -S code -B code/build -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_CXX_COMPILER=g++
	cmake --build code/build -j
	ctest --test-dir code/build --output-on-failure

audit:
	python3 scripts/audit_chapters.py

listings:
	python3 scripts/check_listings.py

solutions:
	python3 scripts/merge_solutions.py

check-links:
	python3 scripts/check_links.py

clean:
	./build.sh clean

help:
	@./build.sh help