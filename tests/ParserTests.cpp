#include "Expression.h"
#include "Error.h"
#include "Parser.h"
#include "Tokenizer.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {

class SourceFile {
public:
	explicit SourceFile(const std::string &source) {
		static unsigned int sequence = 0;
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		path_           = std::filesystem::temp_directory_path() /
				("nedit-nm-parser-" + std::to_string(stamp) + "-" + std::to_string(sequence++) + ".nm");

		std::ofstream file(path_);
		if (!file) {
			throw std::runtime_error("could not create parser test input");
		}
		file << source;
	}

	~SourceFile() {
		std::error_code error;
		std::filesystem::remove(path_, error);
	}

	std::string filename() const {
		return path_.string();
	}

private:
	std::filesystem::path path_;
};

void require(bool condition, const char *message) {
	if (!condition) {
		throw std::runtime_error(message);
	}
}

template <typename Exception, typename Action>
void require_throws(Action action, const char *message) {
	try {
		action();
	} catch (const Exception &) {
		return;
	}
	throw std::runtime_error(message);
}

template <typename T>
const T &as(const Expression *expression) {
	auto result = dynamic_cast<const T *>(expression);
	require(result != nullptr, "unexpected expression node type");
	return *result;
}

std::unique_ptr<Expression> parse_expression(const std::string &source) {
	SourceFile file(source + '\n');
	std::unique_ptr<Expression> expression;
	{
		Parser parser(file.filename());
		expression = parser.parseExpression();
	}

	require(expression != nullptr, "expected a parsed expression");
	return expression;
}

std::string parse_string_literal(const std::string &source) {
	SourceFile file(source);
	Tokenizer tokenizer(file.filename());
	require(tokenizer.size() == 1, "expected one string token");
	require(tokenizer[0].type == Token::String, "expected a string token");
	return tokenizer[0].value;
}

void test_empty_comment() {
	SourceFile file("#\n");
	Tokenizer tokenizer(file.filename());
	require(tokenizer.size() == 1, "empty comment should leave its newline token");
	require(tokenizer[0].type == Token::Newline, "empty comment should be accepted");
}

void test_decimal_integer_literals() {
	for (const std::string &source : {"0", "1", "2147483647"}) {
		SourceFile file(source);
		Tokenizer tokenizer(file.filename());
		require(tokenizer.size() == 1, "decimal integer should produce one token");
		require(tokenizer[0].type == Token::Integer, "decimal integer should be accepted");
	}

	for (const std::string &source : {"00", "012", "0x10", "0X10", "0o10", "0b10"}) {
		SourceFile file(source);
		require_throws<InvalidNumericConstant>(
				[&] { Tokenizer tokenizer(file.filename()); },
				"non-decimal integer notation should be rejected");
	}
}

void test_unterminated_string_reports_error() {
	SourceFile file("x = \"unterminated");
	require_throws<TokenizationError>(
			[&] { Tokenizer tokenizer(file.filename()); },
			"unterminated string should report a tokenization error");
}

void test_unterminated_block_reports_error() {
	const std::string source = "{\nx = 1\n";
	SourceFile file(source);
	Parser parser(file.filename());

	try {
		(void)parser.parseStatement();
	} catch (const MissingClosingBrace &error) {
		require(error.index() == source.size(), "missing-brace error should point to EOF");
		return;
	}

	throw std::runtime_error("unterminated block should report a syntax error");
}

void test_escape_limits_and_nul_rejection() {
	const std::string hex = parse_string_literal("\"\\x123\"");
	require(hex == std::string(1, static_cast<char>(0x12)) + "3",
			"hex escape should consume at most two digits");
	require(parse_string_literal("\"\\1234\"") == "S4",
			"octal escape should consume at most three digits");
	require(static_cast<unsigned char>(parse_string_literal("\"\\xFF\"")[0]) == 0xff,
			"valid hexadecimal byte escape should be preserved");

	require_throws<InvalidEscapeSequence>(
			[] { (void)parse_string_literal("\"\\x\""); },
			"hex escape without digits should fail");
	require_throws<InvalidEscapeSequence>(
			[] { (void)parse_string_literal("\"\\x00\""); },
			"hex NUL escape should fail");
	require_throws<InvalidEscapeSequence>(
			[] { (void)parse_string_literal("\"\\000\""); },
			"octal NUL escape should fail");
	require_throws<InvalidEscapeSequence>(
			[] { (void)parse_string_literal("\"\\400\""); },
			"octal escape above 0377 should fail");
}

void test_left_associative_arithmetic_and_comparisons() {
	auto subtraction = parse_expression("a - b - c");
	const auto &sub_outer = as<BinaryExpression>(subtraction.get());
	require(sub_outer.op == Token::Sub, "expected subtraction at root");
	const auto &sub_inner = as<BinaryExpression>(sub_outer.lhs.get());
	require(sub_inner.op == Token::Sub, "subtraction should associate left-to-right");

	auto comparison = parse_expression("a < b < c");
	const auto &cmp_outer = as<BinaryExpression>(comparison.get());
	require(cmp_outer.op == Token::LessThan, "expected comparison at root");
	const auto &cmp_inner = as<BinaryExpression>(cmp_outer.lhs.get());
	require(cmp_inner.op == Token::LessThan, "comparisons should associate left-to-right");
}

void test_precedence_and_associativity() {
	auto bitwise = parse_expression("a | b & c");
	const auto &or_expression = as<BinaryExpression>(bitwise.get());
	require(or_expression.op == Token::BinaryOr, "bitwise OR should bind below bitwise AND");
	require(as<BinaryExpression>(or_expression.rhs.get()).op == Token::BinaryAnd,
			"bitwise AND should bind more tightly than bitwise OR");

	auto logical = parse_expression("a || b && c");
	const auto &logical_or = as<BinaryExpression>(logical.get());
	require(logical_or.op == Token::LogicalOr, "logical OR should bind below logical AND");
	require(as<BinaryExpression>(logical_or.rhs.get()).op == Token::LogicalAnd,
			"logical AND should bind more tightly than logical OR");

	auto exponent = parse_expression("a ^ b ^ c");
	const auto &power_outer = as<BinaryExpression>(exponent.get());
	require(power_outer.op == Token::Exponent, "expected exponent at root");
	require(as<BinaryExpression>(power_outer.rhs.get()).op == Token::Exponent,
			"exponentiation should remain right-associative");

	auto concatenation = parse_expression("a b c");
	const auto &concat_outer = as<BinaryExpression>(concatenation.get());
	require(concat_outer.op == Token::Concatenate, "expected concatenation at root");
	require(as<BinaryExpression>(concat_outer.lhs.get()).op == Token::Concatenate,
			"concatenation should associate left-to-right");
}

void test_compound_assignment_tokens_and_precedence() {
	auto assignment = parse_expression("a = b &= c |= d");
	const auto &assign = as<BinaryExpression>(assignment.get());
	require(assign.op == Token::Assign, "assignment should remain the outermost operator");

	const auto &and_assign = as<BinaryExpression>(assign.rhs.get());
	require(and_assign.op == Token::BinaryAndAssign, "expected &= token and operator");
	const auto &or_assign = as<BinaryExpression>(and_assign.rhs.get());
	require(or_assign.op == Token::BinaryOrAssign, "compound assignment should associate right-to-left");

	auto low_precedence = parse_expression("a | b &= c");
	const auto &outer = as<BinaryExpression>(low_precedence.get());
	require(outer.op == Token::BinaryAndAssign, "compound assignment should bind below bitwise OR");
	require(as<BinaryExpression>(outer.lhs.get()).op == Token::BinaryOr,
			"bitwise OR should be grouped before compound assignment");
}

void test_leading_underscore_identifier() {
	auto assignment = parse_expression("_local = 1");
	const auto &assign = as<BinaryExpression>(assignment.get());
	require(assign.op == Token::Assign, "expected assignment");
	require(as<AtomExpression>(assign.lhs.get()).value == "_local",
			"identifiers may begin with an underscore");
}

}

int main() {
	try {
		test_empty_comment();
		test_decimal_integer_literals();
		test_unterminated_string_reports_error();
		test_unterminated_block_reports_error();
		test_escape_limits_and_nul_rejection();
		test_left_associative_arithmetic_and_comparisons();
		test_precedence_and_associativity();
		test_compound_assignment_tokens_and_precedence();
		test_leading_underscore_identifier();
	} catch (const std::exception &error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
