#ifndef __NEW_ORDER_SINGLE_DATA_H__
#define __NEW_ORDER_SINGLE_DATA_H__

struct NewOrderSingleData
{
	NewOrderSingleData()
		: use_margin(false), order_price(0), order_value(0)/*, margin_used(0)*/ 
	{}

	bool use_margin;
	float order_price;
	float order_value;
	//float margin_used;
};

#endif