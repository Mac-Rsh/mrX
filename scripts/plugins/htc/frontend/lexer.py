#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
HTC Lexer - Lexical analyzer for Hardware Tree Compiler.

Converts preprocessed source text into a flat stream of tokens while keeping
source spans for later diagnostics.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from ..common import Diagnostics, ErrorCode, SourceLocation, SourceSpan
from .tokens import Token, TokenType
import re


class Lexer:
    """Tokenizes HTC source text into parser-ready lexical tokens."""

    _EOF_CHAR = "\0"
    _PREFIXED_NUMBER_PATTERN = re.compile(r"0[bBoOxX][A-Za-z0-9]*")
    _FLOAT_PATTERN = re.compile(r"\d+\.\d+(?:[eE][+-]?\d+)?[fFlL]?")
    _DECIMAL_PATTERN = re.compile(r"\d+(?:[uUlL]{1,3})?")
    _IDENTIFIER_PATTERN = re.compile(
        r"[#A-Za-z_.][A-Za-z0-9_.+-]*(?:,[A-Za-z0-9_.+-]+)*")
    _OPERATORS = {
        "=": TokenType.ASSIGN,
        "<": TokenType.LT,
        ">": TokenType.GT,
        "&": TokenType.AMPERSAND,
        "@": TokenType.AT,
        ":": TokenType.COLON,
        "/": TokenType.SLASH,
        ";": TokenType.SEMICOLON,
        "{": TokenType.LBRACE,
        "}": TokenType.RBRACE,
        "[": TokenType.LBRACKET,
        "]": TokenType.RBRACKET,
        "(": TokenType.LPAREN,
        ")": TokenType.RPAREN,
        ",": TokenType.COMMA,
        "+": TokenType.PLUS,
        "-": TokenType.MINUS,
        "*": TokenType.STAR,
        "%": TokenType.PERCENT,
        "|": TokenType.PIPE,
        "^": TokenType.CARET,
        "~": TokenType.TILDE,
        "!": TokenType.BANG,
        "?": TokenType.QUESTION,
        "\\": TokenType.BACKSLASH,
    }

    def __init__(self, source: str, file_path: str,
                 diagnostics: Diagnostics | None = None,
                 source_map: list[tuple[str, int]] | None = None) -> None:
        """Initialize lexer state with optional cpp line mapping."""
        self.source = source
        self.file_path = file_path
        self.diagnostics = diagnostics
        self.pos = 0
        self.line = 1
        self.column = 1
        self.tokens: list[Token] = []
        self.source_map = source_map
        self.source_map_index = 0
        if source_map:
            self.file_path, self.line = source_map[0]

    def tokenize(self) -> list[Token]:
        """Scan the full source buffer and return the token list."""
        while self.pos < len(self.source):
            char = self._peek()

            # Skip useless characters
            if char in " \t\r":
                self._advance()
                continue
            if char == "\n":
                self._newline()
                continue
            if char == "/" and self._peek(1) in {"/", "*"}:
                self._skip_comment()
                continue

            # String
            if char == '"':
                self.tokens.append(self._read_string())
                continue

            # Character literal
            if char == "'":
                token = self._read_char()
                if token is not None:
                    self.tokens.append(token)
                continue

            # Number
            if char.isdigit() or (char == "-" and self._peek(1).isdigit()):
                token = self._read_number()
                if token is not None:
                    self.tokens.append(token)
                    continue

            # Operator
            if char in self._OPERATORS:
                self.tokens.append(
                    Token(self._OPERATORS[char], char, self._span(1)))
                self._advance()
                continue

            # Identifier with optional leading '#' (DTS property names)
            if char in "#.":
                self.tokens.append(self._read_identifier())
                continue

            # Identifier
            if char.isalpha() or char == "_":
                self.tokens.append(self._read_identifier())
                continue

            # Unknown
            self._error(ErrorCode.UNKNOWN_TOKEN, "unknown character")
            self._advance()

        # EOF
        eof_location = SourceLocation(self.file_path, self.line, self.column)
        self.tokens.append(Token(TokenType.EOF, "", SourceSpan(eof_location)))
        return self.tokens

    def _read_string(self) -> Token:
        """Read a double-quoted string literal token."""
        start = self._location()
        self._advance()
        chars: list[str] = []
        while self.pos < len(self.source):
            char = self._peek()
            if char == '"':
                self._advance()
                return Token(TokenType.STRING, "".join(chars),
                             SourceSpan(start, self._location()))
            if char == "\\":
                escaped = self._read_escape(start, preserve_byte=True)
                if escaped is not None:
                    chars.append(escaped)
                continue
            if char == "\r" and self._peek(1) == "\n":
                self._error(ErrorCode.UNTERMINATED_STRING,
                            "newline in string literal", SourceSpan(start))
                self._advance()
                self._newline()
                continue
            if char == "\n":
                self._error(ErrorCode.UNTERMINATED_STRING,
                            "newline in string literal", SourceSpan(start))
                self._newline()
                continue
            chars.append(char)
            self._advance()

        self._error(ErrorCode.UNTERMINATED_STRING,
                    "unterminated string literal", SourceSpan(start))
        return Token(TokenType.STRING, "".join(chars),
                     SourceSpan(start, self._location()))

    def _read_char(self) -> Token | None:
        """Read a single-quoted C/DTS character literal."""
        start = self._location()
        self._advance()
        if self.pos >= len(self.source) or self._peek() in {"\n", "\r"}:
            self._error(ErrorCode.UNTERMINATED_STRING,
                        "unterminated character literal", SourceSpan(start))
            return None
        if self._peek() == "\\":
            raw_start = self.pos
            decoded = self._read_escape(start)
            raw_body = self.source[raw_start:self.pos]
            if decoded is None:
                return None
        else:
            raw_body = self._peek()
            self._advance()
        if self._peek() != "'":
            self._error(ErrorCode.UNTERMINATED_STRING,
                        "unterminated character literal", SourceSpan(start))
            return None
        self._advance()
        return Token(TokenType.CHAR, f"'{raw_body}'",
                     SourceSpan(start, self._location()))

    def _read_escape(self, start: SourceLocation, *,
                     preserve_byte: bool = False) -> str | None:
        """Read and decode one backslash escape in a string or char literal."""
        escape_start = self._location()
        self._advance()
        if self.pos >= len(self.source):
            self._error(ErrorCode.UNTERMINATED_STRING,
                        "unterminated string literal", SourceSpan(start))
            return None
        char = self._peek()
        escapes = {
            '"': '"',
            "'": "'",
            "\\": "\\",
            "n": "\n",
            "r": "\r",
            "t": "\t",
            "a": "\a",
            "b": "\b",
            "f": "\f",
            "v": "\v",
        }
        if char in "01234567":
            digits = []
            while len(digits) < 3 and self._peek() in "01234567":
                digits.append(self._peek())
                self._advance()
            return self._escaped_byte(int("".join(digits), 8), preserve_byte)
        if char == "x":
            self._advance()
            hex_digits: list[str] = []
            while len(hex_digits) < 2 and self._peek() in "0123456789abcdefABCDEF":
                hex_digits.append(self._peek())
                self._advance()
            if not hex_digits:
                self._error(ErrorCode.INVALID_ESCAPE,
                            "invalid hex escape sequence: \\x",
                            SourceSpan(escape_start))
                return "x"
            return self._escaped_byte(int("".join(hex_digits), 16), preserve_byte)
        if char not in escapes:
            self._error(ErrorCode.INVALID_ESCAPE,
                        f"invalid escape sequence: \\{char}",
                        SourceSpan(escape_start))
            self._advance()
            return char
        self._advance()
        return escapes[char]

    @staticmethod
    def _escaped_byte(value: int, preserve_byte: bool) -> str:
        """Distinguish escaped high bytes from literal Unicode characters."""
        value &= 0xff
        return chr(0xdc00 + value if preserve_byte and value >= 0x80 else value)

    def _read_number(self) -> Token | None:
        """Read a broad numeric token and defer semantic validation."""
        start = self._location()
        negative = ""
        if self._peek() == "-":
            negative = "-"
            self._advance()

        for pattern, token_type in (
                (self._PREFIXED_NUMBER_PATTERN, TokenType.NUMBER),
                (self._FLOAT_PATTERN, TokenType.FLOAT),
                (self._DECIMAL_PATTERN, TokenType.NUMBER)):
            match = pattern.match(self.source, self.pos)
            if match is not None:
                raw = negative + match.group(0)
                self._advance(len(match.group(0)))
                return Token(token_type, raw,
                             SourceSpan(start, self._location()))

        self._error(ErrorCode.INVALID_NUMBER, "invalid numeric literal",
                    SourceSpan(start))
        return None

    def _read_identifier(self) -> Token:
        """Read an identifier token."""
        start = self._location()
        match = self._IDENTIFIER_PATTERN.match(self.source, self.pos)
        assert match is not None
        value = match.group(0)
        self._advance(len(value))
        return Token(TokenType.IDENTIFIER, value,
                     SourceSpan(start, self._location()))

    def _skip_comment(self) -> None:
        """Skip either a line comment or a block comment."""
        if self._peek(1) == "/":
            self._advance(2)
            while self.pos < len(self.source) and self._peek() != "\n":
                self._advance()
            return

        start = self._location()
        self._advance(2)
        while self.pos < len(self.source):
            if self._peek() == "\n":
                self._newline()
                continue
            if self._peek() == "*" and self._peek(1) == "/":
                self._advance(2)
                return
            self._advance()
        self._error(ErrorCode.UNTERMINATED_COMMENT, "unterminated comment",
                    SourceSpan(start))

    def _span(self, width: int) -> SourceSpan:
        """Build a span at the current position with a fixed width."""
        start = self._location()
        end = SourceLocation(self.file_path, self.line, self.column + width)
        return SourceSpan(start, end)

    def _location(self) -> SourceLocation:
        """Return the current source location."""
        return SourceLocation(self.file_path, self.line, self.column)

    def _peek(self, offset: int = 0) -> str:
        """Peek a source character by relative offset."""
        index = self.pos + offset
        if index >= len(self.source):
            return self._EOF_CHAR
        return self.source[index]

    def _advance(self, width: int = 1) -> None:
        """Advance the lexer cursor by a character width."""
        self.pos += width
        self.column += width

    def _newline(self) -> None:
        """Advance to the next physical source line with mapping support."""
        self.pos += 1
        if self.source_map is not None:
            self.source_map_index += 1
            if self.source_map_index < len(self.source_map):
                self.file_path, self.line = self.source_map[
                    self.source_map_index]
            else:
                self.line += 1
        else:
            self.line += 1
        self.column = 1

    def _error(self, code: ErrorCode, message: str,
               span: SourceSpan | None = None) -> None:
        """Emit a lexer diagnostic when a sink is available."""
        if self.diagnostics is None:
            return
        diagnostic = self.diagnostics.error(code, message)
        if span is not None:
            diagnostic.with_source_span(span)
        else:
            diagnostic.with_span(self.file_path, self.line, self.column)
