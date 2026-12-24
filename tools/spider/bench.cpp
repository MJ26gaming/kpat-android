// SPDX-License-Identifier: GPL-2.0-or-later
#include "spiderposition.h"
#include "spidersearch.h"

#include <QCommandLineParser>
#include <cstdlib>
#include <chrono>
#include <climits>
#include <ctime>
#include <iostream>
#include <sys/resource.h>

namespace S = spidersolver2;
namespace G = Mobile::Spider;
using Clock = std::chrono::steady_clock;

// Model collects automatically. Check the solver's explicit removal steps
// against the actual disappearing runs, including simultaneous stock runs.
bool replay(G::Game game, const S::Result &result)
{
    std::array<int, 10> pending{};
    for (auto step : result.path) {
        if (step.kind == S::Step::Collect) {
            if (step.from >= 10 || pending[step.from] == 0
                || step.index != game.position().columns[step.from].size() + 13 * (pending[step.from] - 1)) {
                return false;
            }
            --pending[step.from];
            continue;
        }
        if (pending != std::array<int, 10>{}) {
            return false;
        }
        const auto before = game.position();
        const bool deal = step.kind == S::Step::Deal;
        if (deal && step.from != 5 - before.stock.size() / 10) {
            return false;
        }
        if (!game.play(deal ? G::Move::dealRow() : G::Move{step.from, step.index, step.to})) {
            return false;
        }
        for (int i = 0; i < 10; ++i) {
            int count = before.columns[i].size() + int(deal);
            if (!deal) {
                const int moved = before.columns[step.from].size() - step.index;
                count += moved * ((i == step.to) - (i == step.from));
            }
            pending[i] = (count - game.position().columns[i].size()) / 13;
        }
    }
    return game.position().won() && pending == std::array<int, 10>{};
}

int main(int argc, char **argv)
{
    // A bare Android shell process has no JVM for QCoreApplication.
    QStringList arguments;
    for (int i = 0; i < argc; ++i) {
        arguments.append(QString::fromLocal8Bit(argv[i]));
    }
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOptions({
        {"deals", "Comma-separated numbers or inclusive ranges", "list", "1"},
        {"suits", "Suit count", "1..4", "1"},
        {"face-up", "Start with exposed columns"},
        {"repeat", "Repetitions", "count", "1"},
        {"workers", "Total workers including caller, 0 for automatic", "count", "1"},
        {"width", "Width per stock group", "count", "150"},
        {"narrow", "Ascending widths to try first", "list", ""},
        {"retry", "Retry unknown at this width", "count", "0"},
        {"ms", "Wall budget in milliseconds", "ms", "0"},
        {"memory", "Search storage budget", "MiB", "192"},
        {"cancel", "Request cancellation after milliseconds", "ms", "0"},
        {"rows", "Deal this many rows before starting", "count", "0"},
    });
    if (!parser.parse(arguments) || parser.isSet("help") || !parser.positionalArguments().isEmpty()) {
        std::cerr << parser.errorText().toStdString() << '\n' << parser.helpText().toStdString();
        return parser.isSet("help") ? 0 : 2;
    }
    auto number = [&](QString value, int min, int max) {
        bool ok;
        int n = value.toInt(&ok);
        if (!ok || n < min || n > max) {
            std::cerr << parser.helpText().toStdString();
            std::exit(2);
        }
        return n;
    };
    S::Options options;
    options.width = number(parser.value("width"), 1, 2000);
    for (auto width : parser.value("narrow").split(',', Qt::SkipEmptyParts)) {
        options.narrowWidths.push_back(number(width, 1, 2000));
    }
    options.workers = number(parser.value("workers"), 0, 8);
    options.retryWidth = number(parser.value("retry"), 0, 2000);
    options.milliseconds = number(parser.value("ms"), 0, 3600000);
    options.memoryMiB = number(parser.value("memory"), 1, 1024);
    int cancel = number(parser.value("cancel"), 0, 3600000);
    int repeat = number(parser.value("repeat"), 1, 10000);
    int suits = number(parser.value("suits"), 1, 4);
    int rows = number(parser.value("rows"), 0, 5);
#ifdef BASELINE
    if (cancel || options.milliseconds || options.retryWidth || !options.narrowWidths.empty() || options.workers != 1 || options.width != 150 || parser.isSet("memory")) {
        std::cerr << parser.helpText().toStdString();
        return 2;
    }
    options.memoryMiB = 0;
#endif
    std::cout << "deal,suits,face_up,rows,run,width,retry,workers,budget_ms,memory_mib,attempts,status,wall_ms,cpu_ms,rss_kib,generated,unique,duplicates,expanded,depth,length,path,cancel_ms" << std::endl;
    for (auto range : parser.value("deals").split(',')) {
        auto ends = range.split('-');
        int first = number(ends.first(), 1, INT_MAX - 1);
        int last = number(ends.last(), first, INT_MAX - 1);
        if (ends.size() > 2) {
            std::cerr << parser.helpText().toStdString();
            std::exit(2);
        }
        for (int seed = first; seed <= last; ++seed) {
            G::Game game({seed, suits, parser.isSet("face-up")});
            for (int i = 0; i < rows; ++i) {
                if (!game.play(G::Move::dealRow())) {
                    return 2;
                }
            }
            auto position = G::solverPosition(game.position());
            for (int run = 1; run <= repeat; ++run) {
                auto cpu = std::clock();
                auto start = Clock::now();
                auto result = S::search(position, options, [&] {
                    return cancel && Clock::now() - start >= std::chrono::milliseconds(cancel);
                });
                double wall = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
                double cpuTime = 1000.0 * (std::clock() - cpu) / CLOCKS_PER_SEC;
                rusage usage{};
                getrusage(RUSAGE_SELF, &usage);
                if (result.status == S::Status::Won && !replay(game, result)) {
                    std::cerr << "Invalid solution on deal " << seed << std::endl;
                    return 1;
                }
                constexpr const char *names[] = {"won", "no_solution", "unknown", "cancelled", "limit"};
                std::cout << seed << ',' << suits << ',' << game.deal().faceUp << ',' << rows << ',' << run << ',' << options.width
                          << ',' << options.retryWidth << ',' << result.workers << ',' << options.milliseconds << ',' << options.memoryMiB
                          << ',' << result.attempts << ',' << names[int(result.status)] << ',' << wall << ',' << cpuTime << ',' << usage.ru_maxrss
                          << ',' << result.generated << ',' << result.unique << ',' << result.generated - result.unique << ',' << result.expanded
                          << ',' << result.depth << ',' << result.path.size() << ',';
                for (auto step : result.path) {
                    std::cout << int(step.kind) << '.' << int(step.from) << '.' << int(step.to) << '.' << int(step.index) << '/';
                }
                std::cout << ',' << (result.status == S::Status::Cancelled ? wall - cancel : 0) << std::endl;
            }
        }
    }
}
