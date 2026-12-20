CC ?= gcc
BISON ?= bison
FLEX ?= flex
CFLAGS ?= -Wall -Wextra -std=gnu11

PARSER_C = src/parser.tab.c
PARSER_H = src/parser.tab.h
LEXER_C = src/lex.yy.c
TARGET = compiler

.PHONY: all clean test

all: $(TARGET)

$(PARSER_C) $(PARSER_H) &: src/parser.y
	$(BISON) -d -o $(PARSER_C) src/parser.y

$(LEXER_C): src/lexer.l $(PARSER_H)
	$(FLEX) -o $(LEXER_C) src/lexer.l

$(TARGET): $(PARSER_C) $(LEXER_C)
	$(CC) $(CFLAGS) -o $(TARGET) $(PARSER_C) $(LEXER_C)

test: $(TARGET)
	@set -eu; \
	for file in tests/valid/*.txt; do \
		if ./$(TARGET) < "$$file"; then echo "PASS (valid): $$file"; \
		else echo "FAIL (valid): $$file"; exit 1; fi; \
	done; \
	for file in tests/invalid/*.txt; do \
		if ./$(TARGET) < "$$file"; then echo "FAIL (invalid): $$file"; exit 1; \
		else echo "PASS (invalid): $$file"; fi; \
	done

clean:
	rm -f $(PARSER_C) $(PARSER_H) $(LEXER_C) $(TARGET)
