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

template <typename Exception>
void require_statement_error(const std::string &source, const char *message) {
	SourceFile file(source);
	Parser parser(file.filename());
	require_throws<Exception>(
			[&] { (void)parser.parseStatement(); },
			message);
}

void test_required_expression_operands() {
	for (const std::string &source : {"x =\n", "x +\n", "x &&\n", "x = !\n", "x = ()\n", "f(x,)\n"}) {
		require_statement_error<MissingExpression>(
				source,
				"incomplete expression should report a missing operand");
	}
}

void test_required_conditions_and_bodies() {
	require_statement_error<MissingExpression>(
			"if ()\nx = 1\n",
			"if condition is required");
	require_statement_error<MissingExpression>(
			"while ()\nx = 1\n",
			"while condition is required");

	for (const std::string &source : {"if (1)\n", "while (1)\n", "for (;;)\n", "if (1)\nx = 1\nelse\n"}) {
		require_statement_error<MissingStatement>(
				source,
				"control-flow body is required");
	}
}

void test_return_and_delete_require_newline() {
	require_statement_error<MissingNewline>(
			"define f {\nreturn 1}",
			"return statement should require a newline");
	require_statement_error<MissingNewline>(
			"delete a[1]",
			"delete statement should require a newline");

	{
		SourceFile file("define f {\nreturn 1\n}\n");
		Parser parser(file.filename());
		auto function = parser.parseFunctionStatement();
		require(!function->statements.empty(), "function should contain its return statement");
		require(dynamic_cast<ReturnStatement *>(function->statements.back().get()) != nullptr,
				"newline-terminated return in a function should parse");
	}

	{
		SourceFile file("delete a[1][2]\n");
		Parser parser(file.filename());
		auto statement = parser.parseStatement();
		require(dynamic_cast<DeleteStatement *>(statement.get()) != nullptr,
				"newline-terminated delete on a nested array should parse");
	}
}

void test_assignable_targets() {
	for (const std::string &source : {
				 "x = 1\n",
				 "x += 1\n",
				 "x = a++\n",
				 "++x\n",
				 "x--\n",
				 "a[1, 2] = 3\n",
				 "++a[1, 2]\n",
				 "x = nested[1][2]\n",
				 "nested[1][2] = 3\n",
				 "nested[1][2] += 3\n",
				 "nested[1][2]++\n",
		 }) {
		SourceFile file(source);
		Parser parser(file.filename());
		require(parser.parseStatement() != nullptr, "valid lvalue should parse");
	}

	for (const std::string &source : {
				 "x = (1 = 2)\n",
				 "x = (a + b) += 1\n",
				 "x = ++1\n",
				 "x = (a++) = 1\n",
				 "x = ++f()\n",
				 "x = a[]++\n",
				 "x = a[][1] = 1\n",
		 }) {
		require_statement_error<InvalidLValue>(
				source,
				"non-assignable expression should report an invalid lvalue");
	}
}

void test_contextual_statements() {
	require_statement_error<BreakOutsideLoop>(
			"break\n",
			"break outside a loop should fail");
	require_statement_error<ContinueOutsideLoop>(
			"continue\n",
			"continue outside a loop should fail");
	require_statement_error<ReturnOutsideFunction>(
			"return 1\n",
			"return outside a function should fail");

	for (const std::string &source : {
				 "while (1)\nbreak\n",
				 "for (;;)\ncontinue\n",
				 "for (key in array)\nbreak\n",
				 "define f {\nwhile (1)\ncontinue\nreturn 1\n}\n",
		 }) {
		SourceFile file(source);
		Parser parser(file.filename());
		require(parser.parseStatement() != nullptr, "statement in a valid context should parse");
	}

	require_statement_error<BreakOutsideLoop>(
			"while (1)\ndefine f {\nbreak\n}\n",
			"function body should not inherit an enclosing loop context");

	for (const std::string &source : {
				 "for (1 in array)\nbreak\n",
				 "for (key + 1 in array)\nbreak\n",
		 }) {
		require_statement_error<InvalidLValue>(
				source,
				"for-in iterator should be an assignable target");
	}

	{
		SourceFile file("for (keys[0] in array)\nbreak\n");
		Parser parser(file.filename());
		require(parser.parseStatement() != nullptr, "array-element iterator should parse");
	}
}

void test_crlf_line_continuations() {
	auto continued = parse_expression("x = 1 \\\r\n + 2");
	const auto &assignment = as<BinaryExpression>(continued.get());
	require(assignment.op == Token::Assign, "expected assignment after CRLF continuation");
	require(as<BinaryExpression>(assignment.rhs.get()).op == Token::Add,
			"continued CRLF expression should preserve its operator");

	require(parse_string_literal("\"a\\\nb\"") == "ab",
			"LF string continuation should omit the line ending");
	require(parse_string_literal("\"a\\\r\nb\"") == "ab",
			"CRLF string continuation should omit the line ending");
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

	auto low_precedence = parse_expression("a &= b | c");
	const auto &outer = as<BinaryExpression>(low_precedence.get());
	require(outer.op == Token::BinaryAndAssign, "compound assignment should bind below bitwise OR");
	require(as<BinaryExpression>(outer.rhs.get()).op == Token::BinaryOr,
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
		test_required_expression_operands();
		test_required_conditions_and_bodies();
		test_return_and_delete_require_newline();
		test_assignable_targets();
		test_contextual_statements();
		test_crlf_line_continuations();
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
