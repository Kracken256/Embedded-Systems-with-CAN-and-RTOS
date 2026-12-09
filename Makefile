# ===========================================================================
#  Makefile — convenience wrapper around build.sh and the code verification.
#
#  make build-pdf   typeset the colour interior PDF
#  make pdf         same as build-pdf
#  make mono        black-ink interior
#  make epub        reflowable EPUB
#  make cover       KDP cover artwork
#  make check       validate the interior against KDP rules
#  make catalogue   regenerate chapters, appendices, and contents.txt
#  make verify-code compile and run the host-side C++20 tests
#  make check-links scan Markdown for broken local links
#  make clean       remove generated files
# ===========================================================================
SHELL := /bin/bash
.PHONY: all build-pdf pdf color mono epub cover check catalogue verify-code check-links clean help

all: build-pdf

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

catalogue:
	python3 scripts/scaffold_chapters.py

verify-code:
	cmake -S code -B code/build -DCMAKE_BUILD_TYPE=Release
	cmake --build code/build -j
	ctest --test-dir code/build --output-on-failure

check-links:
	python3 scripts/check_links.py

clean:
	./build.sh clean

help:
	@./build.sh help