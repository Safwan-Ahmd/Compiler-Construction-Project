CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Iinclude -g -MMD -MP
SRC      = src/Token.cpp src/Lexer.cpp src/AST.cpp src/Parser.cpp \
           src/Semantic.cpp src/CodeGen.cpp src/IRInterpreter.cpp \
           src/Optimizer.cpp src/AsmGen.cpp src/main.cpp
OBJ      = $(SRC:.cpp=.o)
DEP      = $(OBJ:.o=.d)
TARGET   = citu

.PHONY: all clean test demo

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

-include $(DEP)

test: $(TARGET)
	@sh tests/run_tests.sh

demo: $(TARGET)
	@mkdir -p out
	@for p in prog1 prog2 prog3; do \
	  echo "========== $$p =========="; \
	  ./$(TARGET) examples/$$p.citu -o out/$$p --opt2; echo; \
	done

clean:
	rm -f $(OBJ) $(DEP) $(TARGET)
	rm -rf out
