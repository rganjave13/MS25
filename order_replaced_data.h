#ifndef __ORDER_REPLACED_DATA_H__
#define __ORDER_REPLACED_DATA_H__

struct OrderReplacedData
{
	OrderReplacedData()
		: use_margin(false), order_price(0), order_value(0)/*, margin_used(0)*/ 
	{}

	bool use_margin;
	float order_price;
	float order_value;
	//float margin_used;
};

#endif