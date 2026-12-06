#pragma once
#include "concurrency/IVisitedSet.hpp"
#include "core/Config.hpp"
#include "net/IFetcher.hpp"
#include "parse/ILinkExtractor.hpp"

#include <memory>

namespace dc {

/// Factory: maps configuration choices to concrete implementations of the
/// polymorphic interfaces. The rest of the code only sees the interfaces
/// (dependency inversion), so e.g. tests can inject a MockFetcher.
class ComponentFactory {
public:
    static std::unique_ptr<IFetcher>       makeFetcher(const Config& c);
    static std::unique_ptr<ILinkExtractor> makeExtractor(const Config& c);
    static std::unique_ptr<IVisitedSet>    makeVisitedSet(const Config& c);
};

} // namespace dc
