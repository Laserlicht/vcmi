/*
 * Economy.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Economy.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>

namespace classicai
{

namespace
{
constexpr std::array<double, 11> RESOURCE_EFFICIENCY = {0, 0.10, 0.15, 0.20, 0.25, 0.30, 0.35, 0.40, 0.45, 0.50, 0.50};
constexpr std::array<double, 11> ARTIFACT_EFFICIENCY = {0, 0.20, 0.25, 0.30, 0.35, 0.40, 0.45, 0.50, 0.55, 0.60, 0.60};
constexpr int TRADE_KEEP = 20;
constexpr int GIFT_KEEP_GOLD = 10000;
constexpr int GIFT_KEEP_OTHER = 20;
constexpr int GIFT_MINIMUM_GOLD = 1000;
constexpr int GIFT_MINIMUM_OTHER = 5;
constexpr int GIFT_ALLY_MULTIPLE = 5;
}

double marketEfficiency(int marketplaces)
{
	return RESOURCE_EFFICIENCY.at(std::clamp(marketplaces, 0, 10));
}

double artifactMarketEfficiency(int marketplaces)
{
	return ARTIFACT_EFFICIENCY.at(std::clamp(marketplaces, 0, 10));
}

Prices resourcePrices(const Resources & supply, const Resources & demand, int marketplaces)
{
	const double efficiency = marketEfficiency(std::clamp(marketplaces, 1, 10));
	Prices result;
	for(int r = 0; r < 7; ++r)
	{
		const double s = supply[r];
		const double n = demand[r];
		double factor = efficiency;
		if(n > 0 && n <= s)
			factor = (n + (s - n) * efficiency) / s;
		else if(n > 0)
			factor = std::min(s <= 1 ? n : n / s, 1 / efficiency);
		result.price[r] = MARKET_WEIGHT[r] * factor;
	}
	int sum = 0;
	for(int r = 0; r < GOLD; ++r)
		sum = static_cast<int>(sum + result.price[r]);
	result.average = sum / 5;
	return result;
}

int resourceValue(const Resources & amount, const Prices & prices)
{
	int result = 0;
	for(int r = 0; r < 7; ++r)
		result = static_cast<int>(std::clamp(result + amount[r] * prices.price[r], -2.0e9, 2.0e9));
	return result;
}

std::vector<Trade> planTrade(const TradeInput & in)
{
	std::vector<Trade> result;
	const int n = in.units;
	std::set<int> quantities = {n};
	Resources missing{};
	Resources spare{};
	bool anyMissing = false;
	bool anySpare = false;

	for(int r = 0; r < 7; ++r)
	{
		const long long left = in.stock[r] - static_cast<long long>(in.cost[r]) * n;
		if(left < 0 && in.cost[r] > 0)
		{
			missing[r] = static_cast<int>(-left);
			quantities.insert(in.stock[r] / in.cost[r] + 1);
			anyMissing = true;
		}
		else
		{
			long long surplus = left - std::max(TRADE_KEEP, in.reserve[r]);
			surplus = std::min<long long>(surplus, static_cast<long long>(in.supply[r]) - in.demand[r]);
			spare[r] = static_cast<int>(std::max<long long>(0, surplus));
			anySpare = anySpare || spare[r] > 0;
		}
	}
	const int markets = std::min(in.markets, 10);
	if(!anyMissing || !anySpare || markets <= 0)
		return result;

	const double efficiency = marketEfficiency(markets);
	long long purse = 0;
	for(int r = 0; r < 7; ++r)
		purse += static_cast<long long>(spare[r] * MARKET_WEIGHT[r] * efficiency);

	const auto need = [&](int q)
	{
		long long sum = 0;
		for(int r = 0; r < 7; ++r)
			if(missing[r] > 0)
				sum += std::max<long long>(0, static_cast<long long>(in.cost[r]) * q - in.stock[r]) * MARKET_WEIGHT[r];
		return sum;
	};

	const std::vector<int> sorted(quantities.begin(), quantities.end());
	int j = -1;
	for(size_t i = 0; i < sorted.size(); ++i)
		if(need(sorted[i]) <= purse)
			j = static_cast<int>(i);
	if(j < 0)
		return result;

	int quantity = sorted[j];
	if(j + 1 < static_cast<int>(sorted.size()) && quantity + 1 < sorted[j + 1])
	{
		long long unit = 0;
		for(int r = 0; r < 7; ++r)
			if(static_cast<long long>(in.cost[r]) * quantity > in.stock[r])
				unit += static_cast<long long>(in.cost[r]) * MARKET_WEIGHT[r];
		if(unit > 0)
			quantity = static_cast<int>(std::min<long long>(quantity + (purse - need(quantity)) / unit, sorted[j + 1] - 1));
	}
	for(int r = 0; r < 7; ++r)
		if(missing[r] > 0)
			missing[r] = std::max<long long>(0, missing[r] - static_cast<long long>(n - quantity) * in.cost[r]);

	for(int give = 0; give < 7; ++give)
	{
		for(int get = 0; get < 7 && spare[give] > 0; ++get)
		{
			if(missing[get] <= 0 || give == get)
				continue;
			const auto [price, batch] = in.rate(give, get, markets);
			if(price <= 0 || batch <= 0)
				continue;
			// whole batches only: enough for what is missing, at most what is spare
			const int wanted = (missing[get] + batch - 1) / batch;
			const int batches = std::min(wanted, spare[give] / price);
			if(batches <= 0)
				continue;
			const int amount = batches * price;
			result.push_back({give, get, amount});
			spare[give] -= amount;
			missing[get] = std::max(0, missing[get] - batches * batch);
		}
	}
	return result;
}

Resources townReserve(std::vector<WaitingStack> stacks)
{
	// the key is truncated to 16 bits, and the loop needs two entries
	std::stable_sort(stacks.begin(), stacks.end(), [](const WaitingStack & a, const WaitingStack & b)
	{
		const auto key = [](const WaitingStack & s) { return static_cast<int16_t>(static_cast<uint16_t>(static_cast<long long>(s.count) * s.aiValue)); };
		return key(a) > key(b);
	});

	Resources result{};
	if(stacks.size() < 2)
		return result;
	for(int i = 0; i < 2; ++i)
		for(int r = 0; r < 7; ++r)
			result[r] += stacks[i].count * stacks[i].cost[r];
	return result;
}

Resources giftTo(const GiftInput & in)
{
	Resources result{};
	for(int r = 0; r < 7; ++r)
	{
		long long g = static_cast<long long>(in.supply[r]) - in.demand[r];
		if(g <= 0)
			continue;
		g = std::min({g, (static_cast<long long>(in.stock[r]) - in.allyStock[r]) / 2,
			static_cast<long long>(in.stock[r]) - (r == GOLD ? GIFT_KEEP_GOLD : GIFT_KEEP_OTHER)});
		g -= in.reserve[r];
		if(g < (r == GOLD ? GIFT_MINIMUM_GOLD : GIFT_MINIMUM_OTHER) || g < static_cast<long long>(GIFT_ALLY_MULTIPLE) * in.allyStock[r])
			g = 0;
		if(g > 0 && in.allyIsComputer)
			g = std::max<long long>(0, std::min<long long>(g, static_cast<long long>(in.allyDemand[r]) - in.allySupply[r]));
		result[r] = static_cast<int>(std::max<long long>(0, g));
	}
	return result;
}

}
