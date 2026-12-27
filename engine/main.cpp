#include <iostream>

#include "order_book.hpp"

int main() {
    lob::OrderBook book;
    std::cout << "orders in book: " << book.order_count() << "\n";
    std::cout << "has best bid? " << book.best_bid().has_value() << "\n";
    return 0;
}