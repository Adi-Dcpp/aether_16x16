#include "aether/assembler.hpp"
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cctype>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <string_view>

namespace aether::asmbl
{

    namespace
    {
        enum class TokenKind
        {
            EndOfFile,
            NewLine,
            Colon,
            Comma,
            LBracket,
            RBracket,
            Ident,
            Number,
            Equals,
        };

        struct Token
        {
            TokenKind kind = TokenKind::EndOfFile;
            std::string text{};
            std::int64_t numeric_value = 0;
            std::size_t line = 1;
            std::size_t column = 1;
        };

        enum class OperandKind
        {
            Register,
            ImmediateExpr,
            MemDirectExpr,
            MemIndirectExpr,
        };

        struct Operand
        {
            OperandKind kind{};
            Reg reg = Reg::R0;
            std::string symbol{};
            std::int64_t literal = 0;
            bool has_literal_value = false;
            std::size_t line = 1;
            std::size_t column = 1;

            bool has_literal() const noexcept
            {
                return has_literal_value;
            }
        };

        struct InstructionStmt
        {
            std::string mnemonic{};
            std::vector<Operand> operands{};
            std::size_t line = 1;
            std::size_t column = 1;

            // Pass 1
            std::uint16_t address = 0;
            std::uint16_t byte_size = 0;

            // Pass 2
            AddrMode resolved_mode = AddrMode::RegOrImplicit;
            Reg resolved_rd = Reg::R0;
            Reg resolved_rs = Reg::R0;
            bool has_ext16 = false;
            std::uint16_t ext16 = 0;
        };

        // Helper functions

        std::string to_upper(std::string_view str) noexcept
        {
            std::string result(str);
            std::transform(result.begin(), result.end(), result.begin(),
                           [](unsigned char c)
                           { return static_cast<char>(std::toupper(c)); });
            return result;
        }

        void add_diag(std::vector<Diagnostic> &diags, std::string_view file, std::size_t line, std::size_t column, std::string_view message)
        {
            diags.push_back(Diagnostic{
                .file = std::string(file),
                .line = line,
                .column = column,
                .message = std::string(message),
            });
        }

        void append_u16_le(std::vector<std::uint8_t> &out, std::uint16_t value)
        {
            out.push_back(static_cast<std::uint8_t>(value & 0xFF));
            out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
        }

        [[nodiscard]] bool parse_register(std::string_view upper_ident, Reg &out_reg) noexcept
        {
            if (upper_ident.size() < 2 || upper_ident.size() > 3 || upper_ident[0] != 'R')
            {
                return false;
            }
            unsigned val = 0;
            for (std::size_t i = 1; i < upper_ident.size(); ++i)
            {
                const char c = upper_ident[i];
                if (c < '0' || c > '9')
                {
                    return false;
                }
                val = val * 10u + static_cast<unsigned>(c - '0');
            }
            if (val > 15u)
            {
                return false;
            }
            out_reg = static_cast<Reg>(val);
            return true;
        }

        bool parse_opcode(std::string_view upper_mnemonic, OpCode &out_op) noexcept
        {
            static const std::unordered_map<std::string_view, OpCode> opcode_map = {
                {"NOP", OpCode::NOP},
                {"HALT", OpCode::HALT},
                {"EI", OpCode::EI},
                {"DI", OpCode::DI},
                {"IRET", OpCode::IRET},
                {"SWI", OpCode::SWI},
                {"MOV", OpCode::MOV},
                {"MOVB", OpCode::MOVB},
                {"LOAD", OpCode::LOAD},
                {"LOADB", OpCode::LOADB},
                {"STORE", OpCode::STORE},
                {"STOREB", OpCode::STOREB},
                {"XCHG", OpCode::XCHG},
                {"PUSH", OpCode::PUSH},
                {"POP", OpCode::POP},
                {"ADD", OpCode::ADD},
                {"ADC", OpCode::ADC},
                {"SUB", OpCode::SUB},
                {"SBB", OpCode::SBB},
                {"MUL", OpCode::MUL},
                {"DIV", OpCode::DIV},
                {"MOD", OpCode::MOD},
                {"INC", OpCode::INC},
                {"DEC", OpCode::DEC},
                {"NEG", OpCode::NEG},
                {"ADDB", OpCode::ADDB},
                {"SUBB", OpCode::SUBB},
                {"INCB", OpCode::INCB},
                {"DECB", OpCode::DECB},
                {"AND", OpCode::AND},
                {"OR", OpCode::OR},
                {"XOR", OpCode::XOR},
                {"NOT", OpCode::NOT},
                {"ANDB", OpCode::ANDB},
                {"ORB", OpCode::ORB},
                {"XORB", OpCode::XORB},
                {"SHL", OpCode::SHL},
                {"SHR", OpCode::SHR},
                {"SAR", OpCode::SAR},
                {"ROL", OpCode::ROL},
                {"ROR", OpCode::ROR},
                {"RCL", OpCode::RCL},
                {"RCR", OpCode::RCR},
                {"CMP", OpCode::CMP},
                {"CMPB", OpCode::CMPB},
                {"TEST", OpCode::TEST},
                {"TESTB", OpCode::TESTB},
                {"JMP", OpCode::JMP},
                {"JZ", OpCode::JZ},
                {"JNZ", OpCode::JNZ},
                {"JC", OpCode::JC},
                {"JNC", OpCode::JNC},
                {"JN", OpCode::JN},
                {"JNN", OpCode::JNN},
                {"JV", OpCode::JV},
                {"JNV", OpCode::JNV},
                {"CALL", OpCode::CALL},
                {"RET", OpCode::RET},
            };

            auto it = opcode_map.find(upper_mnemonic);
            if (it != opcode_map.end())
            {
                out_op = it->second;
                return true;
            }
            return false;
        }

        [[nodiscard]] bool parse_number_token(
            std::string_view raw,
            std::size_t line,
            std::size_t col,
            std::string_view file,
            std::vector<Diagnostic> &diags,
            std::int64_t &out_val)
        {
            if (raw.size() >= 3 && raw.front() == '\'' && raw.back() == '\'')
            {
                out_val = static_cast<std::int64_t>(static_cast<unsigned char>(raw[1]));
                return true;
            }

            bool neg = false;
            std::size_t idx = 0;
            if (!raw.empty() && (raw[0] == '-' || raw[0] == '+'))
            {
                neg = (raw[0] == '-');
                idx = 1;
            }

            if (idx >= raw.size())
            {
                add_diag(diags, file, line, col, "Invalid numeric literal '" + std::string(raw) + "'");
                return false;
            }

            int base = 10;
            if (idx + 1 < raw.size() && raw[idx] == '0')
            {
                const char p = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[idx + 1])));
                if (p == 'x')
                {
                    base = 16;
                    idx += 2;
                }
                else if (p == 'b')
                {
                    base = 2;
                    idx += 2;
                }
            }

            if (idx >= raw.size())
            {
                add_diag(diags, file, line, col, "Incomplete numeric literal '" + std::string(raw) + "'");
                return false;
            }

            std::uint64_t mag = 0;
            for (; idx < raw.size(); ++idx)
            {
                const char c = raw[idx];
                if (c == '_')
                {
                    continue;
                }
                unsigned digit = 16u;
                if (c >= '0' && c <= '9')
                {
                    digit = static_cast<unsigned>(c - '0');
                }
                else if (c >= 'a' && c <= 'f')
                {
                    digit = static_cast<unsigned>(10 + (c - 'a'));
                }
                else if (c >= 'A' && c <= 'F')
                {
                    digit = static_cast<unsigned>(10 + (c - 'A'));
                }
                if (digit >= static_cast<unsigned>(base))
                {
                    add_diag(diags, file, line, col, "Invalid digit in literal '" + std::string(raw) + "'");
                    return false;
                }
                const std::uint64_t base64 = static_cast<std::uint64_t>(base);
                const std::uint64_t digit64 = static_cast<std::uint64_t>(digit);
                if (mag > (std::numeric_limits<std::uint64_t>::max() - digit64) / base64)
                {
                    add_diag(diags, file, line, col, "Numeric literal overflow '" + std::string(raw) + "'");
                    return false;
                }
                mag = mag * base64 + digit64;
            }

            if (mag > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            {
                add_diag(diags, file, line, col, "Numeric literal out of signed 64-bit range '" + std::string(raw) + "'");
                return false;
            }
            out_val = neg ? -static_cast<std::int64_t>(mag) : static_cast<std::int64_t>(mag);
            return true;
        }

        [[nodiscard]] std::vector<Token> lex_source(
            std::string_view source,
            std::string_view file,
            std::vector<Diagnostic> &diags)
        {
            std::vector<Token> tokens;
            std::size_t i = 0;
            std::size_t line = 1;
            std::size_t col = 1;

            auto advance = [&](std::size_t count = 1)
            {
                for (std::size_t k = 0; k < count && i < source.size(); ++k)
                {
                    if (source[i] == '\n')
                    {
                        ++line;
                        col = 1;
                    }
                    else
                    {
                        ++col;
                    }
                    ++i;
                }
            };

            while (i < source.size())
            {
                const char c = source[i];

                if (c == '\r')
                {
                    advance(1);
                    continue;
                }

                if (c == '\n')
                {
                    tokens.push_back(Token{.kind = TokenKind::NewLine, .text = "\\n", .line = line, .column = col});
                    advance(1);
                    continue;
                }

                if (c == ' ' || c == '\t' || c == '\f' || c == '\v')
                {
                    advance(1);
                    continue;
                }

                if (c == ';')
                {
                    while (i < source.size() && source[i] != '\n')
                    {
                        advance(1);
                    }
                    continue;
                }

                if (c == '/' && i + 1 < source.size() && source[i + 1] == '/')
                {
                    while (i < source.size() && source[i] != '\n')
                    {
                        advance(1);
                    }
                    continue;
                }

                const std::size_t tok_line = line;
                const std::size_t tok_col = col;

                if (c == ':')
                {
                    tokens.push_back(Token{.kind = TokenKind::Colon, .text = ":", .line = tok_line, .column = tok_col});
                    advance(1);
                    continue;
                }
                if (c == ',')
                {
                    tokens.push_back(Token{.kind = TokenKind::Comma, .text = ",", .line = tok_line, .column = tok_col});
                    advance(1);
                    continue;
                }
                if (c == '=')
                {
                    tokens.push_back(Token{.kind = TokenKind::Equals, .text = "=", .line = tok_line, .column = tok_col});
                    advance(1);
                    continue;
                }
                if (c == '[')
                {
                    tokens.push_back(Token{.kind = TokenKind::LBracket, .text = "[", .line = tok_line, .column = tok_col});
                    advance(1);
                    continue;
                }
                if (c == ']')
                {
                    tokens.push_back(Token{.kind = TokenKind::RBracket, .text = "]", .line = tok_line, .column = tok_col});
                    advance(1);
                    continue;
                }

                if (c == '\'')
                {
                    const std::size_t start = i;
                    advance(1);
                    if (i >= source.size() || source[i] == '\n')
                    {
                        add_diag(diags, file, tok_line, tok_col, "Unterminated character literal");
                        continue;
                    }
                    advance(1);
                    if (i >= source.size() || source[i] != '\'')
                    {
                        add_diag(diags, file, tok_line, tok_col, "Expected closing single quote in character literal");
                        continue;
                    }
                    advance(1);
                    const std::string_view raw = source.substr(start, i - start);
                    std::int64_t val = 0;
                    if (parse_number_token(raw, tok_line, tok_col, file, diags, val))
                    {
                        tokens.push_back(Token{
                            .kind = TokenKind::Number,
                            .text = std::string(raw),
                            .numeric_value = val,
                            .line = tok_line,
                            .column = tok_col,
                        });
                    }
                    continue;
                }

                if (std::isdigit(static_cast<unsigned char>(c)) ||
                    ((c == '-' || c == '+') && i + 1 < source.size() &&
                     std::isdigit(static_cast<unsigned char>(source[i + 1]))))
                {
                    const std::size_t start = i;
                    advance(1);
                    while (i < source.size() &&
                           (std::isalnum(static_cast<unsigned char>(source[i])) || source[i] == '_'))
                    {
                        advance(1);
                    }
                    const std::string_view raw = source.substr(start, i - start);
                    std::int64_t val = 0;
                    if (parse_number_token(raw, tok_line, tok_col, file, diags, val))
                    {
                        tokens.push_back(Token{
                            .kind = TokenKind::Number,
                            .text = std::string(raw),
                            .numeric_value = val,
                            .line = tok_line,
                            .column = tok_col,
                        });
                    }
                    continue;
                }

                if (std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '.')
                {
                    const std::size_t start = i;
                    advance(1);
                    while (i < source.size() &&
                           (std::isalnum(static_cast<unsigned char>(source[i])) ||
                            source[i] == '_' || source[i] == '.'))
                    {
                        advance(1);
                    }
                    tokens.push_back(Token{
                        .kind = TokenKind::Ident,
                        .text = std::string(source.substr(start, i - start)),
                        .line = tok_line,
                        .column = tok_col,
                    });
                    continue;
                }

                add_diag(diags, file, tok_line, tok_col, std::string("Unexpected character '") + c + "'");
                advance(1);
            }

            tokens.push_back(Token{.kind = TokenKind::EndOfFile, .text = "", .line = line, .column = col});
            return tokens;
        }

        [[nodiscard]] bool to_u16_checked(
            std::int64_t value,
            std::string_view file,
            std::size_t line,
            std::size_t col,
            std::vector<Diagnostic> &diags,
            std::uint16_t &out_u16)
        {
            if (value < -32768 || value > 65535)
            {
                add_diag(
                    diags,
                    file,
                    line,
                    col,
                    "Value " + std::to_string(value) + " out of 16-bit range [-32768, 65535]");
                return false;
            }
            out_u16 = static_cast<std::uint16_t>(static_cast<std::int16_t>(value));
            return true;
        }

        [[nodiscard]] bool eval_expr(
            const Operand &op,
            const std::unordered_map<std::string, std::int64_t> &symbols,
            std::string_view file,
            std::vector<Diagnostic> &diags,
            std::int64_t &out_val)
        {
            if (op.has_literal())
            {
                out_val = op.literal;
                return true;
            }
            const auto it = symbols.find(op.symbol);
            if (it == symbols.end())
            {
                add_diag(diags, file, op.line, op.column, "Undefined symbol '" + op.symbol + "'");
                return false;
            }
            out_val = it->second;
            return true;
        }

    } // namespace

    AssembleResult assemble_source(
        std::string_view source,
        std::string_view file_name,
        const AssembleOptions &options)
    {
        AssembleResult result{};
        std::vector<Token> tokens = lex_source(source, file_name, result.diagnostics);
        std::unordered_map<std::string, std::int64_t> symbols{};
        std::vector<InstructionStmt> instructions{};
        struct PendingEqu
        {
            std::string name;
            std::string reference;
            std::size_t line;
            std::size_t column;
        };
        std::vector<PendingEqu> pending_equ{};

        std::size_t idx = 0;

        auto peek = [&](std::size_t offset = 0) -> const Token &
        {
            if (idx + offset >= tokens.size())
            {
                return tokens.back();
            }
            return tokens[idx + offset];
        };

        auto consume = [&]() -> const Token &
        {
            const Token &t = peek(0);
            if (idx < tokens.size())
            {
                ++idx;
            }
            return t;
        };

        auto skip_newlines = [&]()
        {
            while (peek().kind == TokenKind::NewLine)
            {
                consume();
            }
        };

        auto parse_operand = [&](Operand &out_op) -> bool
        {
            const Token &t = peek(0);
            out_op.line = t.line;
            out_op.column = t.column;

            if (t.kind == TokenKind::LBracket)
            {
                consume();
                const Token &inner = peek(0);

                if (inner.kind == TokenKind::Ident)
                {
                    Reg r{};
                    if (parse_register(to_upper(inner.text), r))
                    {
                        consume();
                        if (peek(0).kind != TokenKind::RBracket)
                        {
                            add_diag(result.diagnostics, file_name, peek(0).line, peek(0).column, "Expected ']' after register");
                            return false;
                        }
                        consume();
                        out_op.kind = OperandKind::MemIndirectExpr;
                        out_op.reg = r;
                        return true;
                    }
                    consume();
                    if (peek(0).kind != TokenKind::RBracket)
                    {
                        add_diag(result.diagnostics, file_name, peek(0).line, peek(0).column, "Expected ']' after address symbol");
                        return false;
                    }
                    consume();
                    out_op.kind = OperandKind::MemDirectExpr;
                    out_op.symbol = inner.text;
                    return true;
                }
                if (inner.kind == TokenKind::Number)
                {
                    consume();
                    if (peek(0).kind != TokenKind::RBracket)
                    {
                        add_diag(result.diagnostics, file_name, peek(0).line, peek(0).column, "Expected ']' after memory address");
                        return false;
                    }
                    consume();
                    out_op.kind = OperandKind::MemDirectExpr;
                    out_op.literal = inner.numeric_value;
                    out_op.has_literal_value = true;
                    return true;
                }
                add_diag(result.diagnostics, file_name, inner.line, inner.column, "Expected register, symbol, or address inside '[' ... ']'");
                return false;
            }

            if (t.kind == TokenKind::Ident)
            {
                Reg r{};
                if (parse_register(to_upper(t.text), r))
                {
                    consume();
                    out_op.kind = OperandKind::Register;
                    out_op.reg = r;
                    return true;
                }

                consume();
                out_op.kind = OperandKind::ImmediateExpr;
                out_op.symbol = t.text;
                out_op.literal = t.numeric_value;
                return true;
            }

            if (t.kind == TokenKind::Number)
            {
                consume();
                out_op.kind = OperandKind::ImmediateExpr;
                out_op.literal = t.numeric_value;
                out_op.has_literal_value = true;
                return true;
            }

            add_diag(result.diagnostics, file_name, t.line, t.column, "Expected operand, got '" + t.text + "'");
            return false;
        };

        std::size_t current_offset = 0;

        while (peek(0).kind != TokenKind::EndOfFile)
        {

            skip_newlines();
            if (peek(0).kind == TokenKind::EndOfFile)
            {
                break;
            }

            const Token &first = peek(0);

            if (first.kind == TokenKind::Ident && peek(1).kind == TokenKind::Equals)
            {
                const std::string sym_name = consume().text;
                consume(); //   '='
                const Token &val_tok = peek(0);
                std::int64_t val = 0;
                if (val_tok.kind == TokenKind::Number)
                {
                    val = consume().numeric_value;
                }
                else if (val_tok.kind == TokenKind::Ident)
                {
                    const std::string ref = consume().text;
                    const auto it = symbols.find(ref);
                    if (it == symbols.end())
                    {
                        pending_equ.push_back(PendingEqu{
                            .name = sym_name,
                            .reference = ref,
                            .line = val_tok.line,
                            .column = val_tok.column,
                        });
                        continue;
                    }
                    val = it->second;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, val_tok.line, val_tok.column, "Expected constant value after '='");
                    continue;
                }
                symbols[sym_name] = val;
                if (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
                {
                    add_diag(result.diagnostics, file_name, peek(0).line, peek(0).column, "Unexpected trailing token on constant line");
                }
                continue;
            }

            if (first.kind == TokenKind::Ident && to_upper(first.text) == ".EQU")
            {
                consume(); // .equ
                const Token &name_tok = peek(0);
                if (name_tok.kind != TokenKind::Ident)
                {
                    add_diag(result.diagnostics, file_name, name_tok.line, name_tok.column, "Expected symbol name after .equ");
                    continue;
                }
                const std::string sym_name = consume().text;
                if (peek(0).kind == TokenKind::Comma || peek(0).kind == TokenKind::Equals)
                {
                    consume();
                }
                const Token &val_tok = peek(0);
                std::int64_t val = 0;
                if (val_tok.kind == TokenKind::Number)
                {
                    val = consume().numeric_value;
                }
                else if (val_tok.kind == TokenKind::Ident)
                {
                    const std::string ref = consume().text;
                    const auto it = symbols.find(ref);
                    if (it == symbols.end())
                    {
                        pending_equ.push_back(PendingEqu{
                            .name = sym_name,
                            .reference = ref,
                            .line = val_tok.line,
                            .column = val_tok.column,
                        });
                        continue;
                    }
                    val = it->second;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, val_tok.line, val_tok.column, "Expected literal or symbol in .equ");
                    continue;
                }
                symbols[sym_name] = val;
                continue;
            }

            while (peek(0).kind == TokenKind::Ident && peek(1).kind == TokenKind::Colon)
            {
                const std::string label_name = consume().text; // consumes identifier
                consume();                                     // consumes ':'
                const std::int64_t addr = static_cast<std::int64_t>(options.load_address) +
                                          static_cast<std::int64_t>(current_offset);
                symbols[label_name] = addr;
            }

            if (peek(0).kind == TokenKind::NewLine || peek(0).kind == TokenKind::EndOfFile)
            {
                continue;
            }

            const Token &mn_tok = peek(0);
            if (mn_tok.kind != TokenKind::Ident)
            {
                add_diag(result.diagnostics, file_name, mn_tok.line, mn_tok.column,
                         "Expected instruction mnemonic, got '" + mn_tok.text + "'");
                while (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
                {
                    consume();
                }
                continue;
            }

            InstructionStmt stmt{};
            stmt.mnemonic = to_upper(consume().text);
            stmt.line = mn_tok.line;
            stmt.column = mn_tok.column;
            stmt.address = static_cast<std::uint16_t>(static_cast<std::size_t>(options.load_address + current_offset) & 0xFFFFu);

            if (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
            {
                Operand op0{};
                if (!parse_operand(op0))
                {
                    while (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
                    {
                        consume();
                    }
                    continue;
                }
                stmt.operands.push_back(std::move(op0));

                if (peek(0).kind == TokenKind::Comma)
                {
                    consume();
                    Operand op1{};
                    if (!parse_operand(op1))
                    {
                        while (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
                        {
                            consume();
                        }
                        continue;
                    }
                    stmt.operands.push_back(std::move(op1));
                }
                if (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
                {
                    add_diag(result.diagnostics, file_name, peek(0).line, peek(0).column, "Unexpected trailing token after operands");
                    while (peek(0).kind != TokenKind::NewLine && peek(0).kind != TokenKind::EndOfFile)
                    {
                        consume();
                    }
                    continue;
                }
            }

            OpCode op{};
            if (!parse_opcode(stmt.mnemonic, op))
            {
                add_diag(result.diagnostics, file_name, stmt.line, stmt.column, "Unknown instruction '" + stmt.mnemonic + "'");
                continue;
            }

            bool need_ext = false;
            for (const Operand &op : stmt.operands)
            {
                if (op.kind == OperandKind::ImmediateExpr || op.kind == OperandKind::MemDirectExpr)
                {
                    need_ext = true;
                }
            }
            stmt.byte_size = need_ext ? 4u : 2u;
            current_offset += stmt.byte_size;
            instructions.push_back(std::move(stmt));
        }

        bool resolved_pending = true;
        while (resolved_pending)
        {
            resolved_pending = false;
            for (auto it = pending_equ.begin(); it != pending_equ.end();)
            {
                const auto reference = symbols.find(it->reference);
                if (reference == symbols.end())
                {
                    ++it;
                    continue;
                }
                symbols[it->name] = reference->second;
                it = pending_equ.erase(it);
                resolved_pending = true;
            }
        }
        for (const PendingEqu &pending : pending_equ)
        {
            add_diag(
                result.diagnostics,
                file_name,
                pending.line,
                pending.column,
                "Undefined symbol '" + pending.reference + "' in constant");
        }

        if (!result.diagnostics.empty())
        {
            return result;
        }

        // Pass 2: Resolve operands and generate machine code
        for (auto &stmt : instructions)
        {
            OpCode op{};
            if (!parse_opcode(stmt.mnemonic, op))
            {
                add_diag(result.diagnostics, file_name, stmt.line, stmt.column, "Unknown instruction '" + stmt.mnemonic + "'");
                continue;
            }

            stmt.resolved_mode = AddrMode::RegOrImplicit;
            stmt.resolved_rd = Reg::R0;
            stmt.resolved_rs = Reg::R0;
            stmt.has_ext16 = false;
            stmt.ext16 = 0;

            // Implicit 0 operand Instructions

            if (op == OpCode::NOP || op == OpCode::HALT || op == OpCode::EI || op == OpCode::DI || op == OpCode::IRET || op == OpCode::RET)
            {
                if (!stmt.operands.empty())
                {
                    add_diag(result.diagnostics, file_name, stmt.operands[0].line, stmt.operands[0].column, "Unexpected operand for instruction '" + stmt.mnemonic + "'");
                    continue;
                }
            }

            // JUMP / CALL / SWI (1 operand : register or immediate or memory)

            else if (op == OpCode::JMP || op == OpCode::JZ || op == OpCode::JNZ ||
                     op == OpCode::JC || op == OpCode::JNC || op == OpCode::JN ||
                     op == OpCode::JNN || op == OpCode::JV || op == OpCode::JNV ||
                     op == OpCode::CALL || op == OpCode::SWI)
            {
                if (stmt.operands.size() != 1)
                {
                    add_diag(result.diagnostics, file_name, stmt.line, stmt.column, "Expected 1 operand for instruction '" + stmt.mnemonic + "'");
                    continue;
                }

                const Operand &o0 = stmt.operands[0];

                if (o0.kind == OperandKind::Register)
                {
                    stmt.resolved_mode = AddrMode::RegOrImplicit;
                    stmt.resolved_rd = o0.reg;
                }
                else if (o0.kind == OperandKind::ImmediateExpr)
                {
                    std::int64_t val = 0;
                    if (!eval_expr(o0, symbols, file_name, result.diagnostics, val))
                    {
                        continue;
                    }
                    std::uint16_t u = 0;
                    if (!to_u16_checked(val, file_name, o0.line, o0.column, result.diagnostics, u))
                    {
                        continue;
                    }
                    stmt.resolved_mode = AddrMode::Immediate16;
                    stmt.has_ext16 = true;
                    stmt.ext16 = u;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, o0.line, o0.column, "Invalid operand type for instruction '" + stmt.mnemonic + "'");
                    continue;
                }
            }
            // PUSH (1 operand: register or immediate/label)
            else if (op == OpCode::PUSH)
            {
                if (stmt.operands.size() != 1)
                {
                    add_diag(result.diagnostics, file_name, stmt.line, stmt.column, "PUSH expects 1 operand");
                    continue;
                }
                const Operand &o0 = stmt.operands[0];
                if (o0.kind == OperandKind::Register)
                {
                    stmt.resolved_mode = AddrMode::RegOrImplicit;
                    stmt.resolved_rs = o0.reg;
                }
                else if (o0.kind == OperandKind::ImmediateExpr)
                {
                    std::int64_t val = 0;
                    if (!eval_expr(o0, symbols, file_name, result.diagnostics, val))
                    {
                        continue;
                    }
                    std::uint16_t u = 0;
                    if (!to_u16_checked(val, file_name, o0.line, o0.column, result.diagnostics, u))
                    {
                        continue;
                    }
                    stmt.resolved_mode = AddrMode::Immediate16;
                    stmt.has_ext16 = true;
                    stmt.ext16 = u;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, o0.line, o0.column, "Invalid operand for PUSH");
                    continue;
                }
            }
            // Unary register instructions: POP, INC, DEC, NEG, NOT, INCB, DECB
            else if (op == OpCode::POP || op == OpCode::INC || op == OpCode::DEC ||
                     op == OpCode::NEG || op == OpCode::NOT || op == OpCode::INCB ||
                     op == OpCode::DECB)
            {
                if (stmt.operands.size() != 1 || stmt.operands[0].kind != OperandKind::Register)
                {
                    add_diag(result.diagnostics, file_name, stmt.line, stmt.column, stmt.mnemonic + " expects a single register operand");
                    continue;
                }
                stmt.resolved_mode = AddrMode::RegOrImplicit;
                stmt.resolved_rd = stmt.operands[0].reg;
            }
            // Memory load instructions: LOAD, LOADB -> rd, [addr16] or rd, [rs]
            else if (op == OpCode::LOAD || op == OpCode::LOADB)
            {
                if (stmt.operands.size() != 2 || stmt.operands[0].kind != OperandKind::Register)
                {
                    add_diag(result.diagnostics, file_name, stmt.line, stmt.column, stmt.mnemonic + " expects: reg, [addr_or_reg]");
                    continue;
                }
                stmt.resolved_rd = stmt.operands[0].reg;
                const Operand &mem_op = stmt.operands[1];
                if (mem_op.kind == OperandKind::MemIndirectExpr)
                {
                    stmt.resolved_mode = AddrMode::MemIndirect;
                    stmt.resolved_rs = mem_op.reg;
                }
                else if (mem_op.kind == OperandKind::MemDirectExpr)
                {
                    std::int64_t val = 0;
                    if (!eval_expr(mem_op, symbols, file_name, result.diagnostics, val))
                    {
                        continue;
                    }
                    std::uint16_t addr = 0;
                    if (!to_u16_checked(val, file_name, mem_op.line, mem_op.column, result.diagnostics, addr))
                    {
                        continue;
                    }
                    stmt.resolved_mode = AddrMode::MemDirect;
                    stmt.has_ext16 = true;
                    stmt.ext16 = addr;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, mem_op.line, mem_op.column, stmt.mnemonic + " second operand must be [addr] or [reg]");
                    continue;
                }
            }
            // Memory store instructions: STORE, STOREB -> [addr16], rs or [rd], rs
            else if (op == OpCode::STORE || op == OpCode::STOREB)
            {
                if (stmt.operands.size() != 2 || stmt.operands[1].kind != OperandKind::Register)
                {
                    add_diag(result.diagnostics, file_name, stmt.line, stmt.column, stmt.mnemonic + " expects: [addr_or_reg], reg");
                    continue;
                }
                const Operand &mem_op = stmt.operands[0];
                stmt.resolved_rs = stmt.operands[1].reg;
                if (mem_op.kind == OperandKind::MemIndirectExpr)
                {
                    stmt.resolved_mode = AddrMode::MemIndirect;
                    stmt.resolved_rd = mem_op.reg;
                }
                else if (mem_op.kind == OperandKind::MemDirectExpr)
                {
                    std::int64_t val = 0;
                    if (!eval_expr(mem_op, symbols, file_name, result.diagnostics, val))
                    {
                        continue;
                    }
                    std::uint16_t addr = 0;
                    if (!to_u16_checked(val, file_name, mem_op.line, mem_op.column, result.diagnostics, addr))
                    {
                        continue;
                    }
                    stmt.resolved_mode = AddrMode::MemDirect;
                    stmt.has_ext16 = true;
                    stmt.ext16 = addr;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, mem_op.line, mem_op.column, stmt.mnemonic + " first operand must be [addr] or [reg]");
                    continue;
                }
            }
            // Two-operand ALU / transfer / shift / compare instructions: rd, rs_or_imm16
            else
            {
                if (stmt.operands.size() != 2 || stmt.operands[0].kind != OperandKind::Register)
                {
                    add_diag(result.diagnostics, file_name, stmt.line, stmt.column, stmt.mnemonic + " expects: reg, reg_or_imm16");
                    continue;
                }
                stmt.resolved_rd = stmt.operands[0].reg;
                const Operand &rhs = stmt.operands[1];
                if (rhs.kind == OperandKind::Register)
                {
                    stmt.resolved_mode = AddrMode::RegOrImplicit;
                    stmt.resolved_rs = rhs.reg;
                }
                else if (rhs.kind == OperandKind::ImmediateExpr)
                {
                    std::int64_t val = 0;
                    if (!eval_expr(rhs, symbols, file_name, result.diagnostics, val))
                    {
                        continue;
                    }
                    std::uint16_t imm = 0;
                    if (!to_u16_checked(val, file_name, rhs.line, rhs.column, result.diagnostics, imm))
                    {
                        continue;
                    }
                    stmt.resolved_mode = AddrMode::Immediate16;
                    stmt.has_ext16 = true;
                    stmt.ext16 = imm;
                }
                else
                {
                    add_diag(result.diagnostics, file_name, rhs.line, rhs.column, "Invalid second operand for " + stmt.mnemonic);
                    continue;
                }
            }
            if (result.diagnostics.empty())
            {
                const std::uint16_t base_word = encode_instruction(
                    op,
                    stmt.resolved_rd,
                    stmt.resolved_rs,
                    stmt.resolved_mode);
                append_u16_le(result.code, base_word);
                if (stmt.has_ext16)
                {
                    append_u16_le(result.code, stmt.ext16);
                }
            }
        }
        if (!result.diagnostics.empty())
        {
            result.code.clear();
            return result;
        }

        if (result.code.empty())
        {
            add_diag(result.diagnostics, file_name, 1, 1, "Program contains no executable instructions");
            return result;
        }

        result.aex_image = aex::build_aex_image(
            result.code.data(),
            result.code.size(),
            options.load_address,
            options.entry_point,
            options.isa_version);

        if (!result.aex_image.ok())
        {
            add_diag(result.diagnostics, file_name, 1, 1, "Failed to build .aex image: " + result.aex_image.error);
        }

        return result;
    }

    AssembleResult assemble_file(
        std::string_view file_path,
        const AssembleOptions &options)
    {
        const std::string path_str(file_path);
        std::ifstream in(path_str);
        if (!in.is_open())
        {
            AssembleResult res{};
            add_diag(res.diagnostics, path_str, 1, 1, "Failed to open assembly file '" + path_str + "'");
            return res;
        }

        std::ostringstream ss;
        ss << in.rdbuf();
        return assemble_source(ss.str(), path_str, options);
    }
} // namespace aether::asmbl