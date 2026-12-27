#include <iostream>

#include "order_book.hpp"

static void print(const std::vector<lob::Event>& events) {
    static const char* names[] = {"Accepted", "Trade", "Cancelled", "Modified", "Rejected"};
    for (const auto& e : events) std::cout << "  " << names[e.index()] << "\n";
}

int main() {
    lob::OrderBook book;

    std::cout << "limit(1, Buy, 100, 4):\n";
    print(book.limit(1, lob::Side::Buy, 100, 4));
    std::cout << "limit(2, Sell, 102, 5):\n";
    print(book.limit(2, lob::Side::Sell, 102, 5));
    std::cout << "duplicate id 1:\n";
    print(book.limit(1, lob::Side::Buy, 99, 3));
    std::cout << "qty 0:\n";
    print(book.limit(3, lob::Side::Buy, 99, 0));
    std::cout << "price 0:\n";
    print(book.limit(4, lob::Side::Sell, 0, 5));

    std::cout << "orders in book: " << book.order_count() << "\n";
    std::cout << "best bid: " << *book.best_bid() << "\n";
    std::cout << "best ask: " << *book.best_ask() << "\n";
    return 0;
}