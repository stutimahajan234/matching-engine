#include <iostream>
#include <variant>

#include "order_book.hpp"

struct Printer {
    void operator()(const lob::Accepted& e) const {
        std::cout << "  Accepted(" << e.id << ", " << (e.side == lob::Side::Buy ? "Buy" : "Sell")
                  << ", ";
        if (e.price == 0) std::cout << "market"; else std::cout << e.price;
        std::cout << ", " << e.qty << ")\n";
    }
    void operator()(const lob::Trade& e) const {
        std::cout << "  Trade(buy=" << e.buy_id << ", sell=" << e.sell_id
                  << ", price=" << e.price << ", qty=" << e.qty << ")\n";
    }
    void operator()(const lob::Cancelled& e) const {
        std::cout << "  Cancelled(" << e.id << ", " << e.remaining_qty << ")\n";
    }
    void operator()(const lob::Modified& e) const {
        std::cout << "  Modified(" << e.id << ", " << e.new_qty << ")\n";
    }
    void operator()(const lob::Rejected& e) const {
        std::cout << "  Rejected(" << e.id << ")\n";
    }
};

static void print(const std::vector<lob::Event>& events) {
    for (const auto& e : events) std::visit(Printer{}, e);
}

static void show(const lob::OrderBook& book) {
    std::cout << "  orders: " << book.order_count();
    if (book.best_bid()) std::cout << " | best bid: " << *book.best_bid();
    if (book.best_ask()) std::cout << " | best ask: " << *book.best_ask();
    std::cout << "\n";
}

int main() {
    using lob::Side;
    lob::OrderBook book;

    // Starting book from spec section 7
    book.limit(1, Side::Sell, 102, 5);
    book.limit(2, Side::Sell, 101, 3);
    book.limit(3, Side::Sell, 101, 2);
    book.limit(4, Side::Buy, 100, 4);
    book.limit(5, Side::Buy, 99, 6);

    std::cout << "Example 1: Limit(6, Buy, 101, 7)\n";
    print(book.limit(6, Side::Buy, 101, 7));
    show(book);

    std::cout << "Example 2: Market(7, Sell, 9)\n";
    print(book.market(7, Side::Sell, 9));
    show(book);
    return 0;
}