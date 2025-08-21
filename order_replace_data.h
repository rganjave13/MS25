#ifndef __ORDER_REPLACE_DATA_H__
#define __ORDER_REPLACE_DATA_H__
#include <string>
struct OrderReplaceData
{
	OrderReplaceData()
		: order_price(0.0), order_value(0.0),
		order_value_delta(0.0), buy_new(false), open_close(POSTYPE_OPEN), put_or_call(0), contract_size(1.0), underlying(""), underlying_product(""), symbol("") {}

	double order_price;
	double order_value;
	double order_value_delta;
	bool buy_new;
	signed char open_close;
	signed char put_or_call;
	double contract_size;
	const char* underlying;
	std::string underlying_product;
	const char* symbol;
};

#endif