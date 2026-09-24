CXX ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -I.

.PHONY: test clean

test:
	$(CXX) $(CXXFLAGS) test/test_all.cpp -o /tmp/ajaxmonitor_test && /tmp/ajaxmonitor_test

clean:
	rm -f /tmp/ajaxmonitor_test
