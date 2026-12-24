/*
 * Economy.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <functional>
#include <vector>

namespace classicai
{

/// Wood, mercury, ore, sulfur, crystal, gems, gold
using Resources = std::array<int, 7>;
constexpr int GOLD = 6;
constexpr std::array<int, 7> MARKET_WEIGHT = {250, 500, 250, 500, 500, 500, 1};

struct Prices
{
	std::array<double, 7> price{};
	int average = 0;
};

/// Efficiency of resource trades with the given number of marketplaces
double marketEfficiency(int marketplaces);
/// Efficiency of the artifact merchants
double artifactMarketEfficiency(int marketplaces);

/// Scarcity prices from supply (stock plus two days of production) and demand
Prices resourcePrices(const Resources & supply, const Resources & demand, int marketplaces);

/// Value of resources by their scarcity prices, truncated after each resource
int resourceValue(const Resources & amount, const Prices & prices);

struct Trade
{
	int give = 0;
	int get = 0;
	int amount = 0; ///< units of `give` handed over
};

struct TradeInput
{
	Resources cost{}; ///< of one unit of what is wanted
	int units = 1;
	Resources stock{};
	Resources reserve{};
	Resources supply{};
	Resources demand{};
	int markets = 0;
	/// Units of `get` received for `amount` units of `give`, by the rates of the game
	std::function<int(int give, int get, int amount, int markets)> received;
	/// Units of `give` needed for one batch and what the batch brings
	std::function<std::pair<int, int>(int give, int get, int markets)> rate;
};

/// Sells spare resources to pay for `units` of something, or for as many as the spare resources allow
std::vector<Trade> planTrade(const TradeInput & input);

/// Reserve of one town: the cost of the two waiting stacks with the highest value
struct WaitingStack
{
	int count = 0;
	int aiValue = 0;
	Resources cost{}; ///< of one creature
};
Resources townReserve(std::vector<WaitingStack> stacks);

struct GiftInput
{
	Resources supply{};
	Resources demand{};
	Resources stock{};
	Resources reserve{};
	Resources allyStock{};
	Resources allySupply{};
	Resources allyDemand{};
	bool allyIsComputer = true;
};
Resources giftTo(const GiftInput & input);

}
