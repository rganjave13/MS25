#ifndef __ORDER_CANCEL_REJECT_DATA_H__
#define __ORDER_CANCEL_REJECT_DATA_H__

struct OrderCancelRejectData
{
	OrderCancelRejectData()
		: use_margin(false), order_price(0), ori_order_price(0),
		order_value(0), ori_order_value(0)/*, margin_used(0)*/ 
	{}

	bool use_margin;
	float order_price;
	float ori_order_price;
	float order_value;
	float ori_order_value;
	//float margin_used;
};

#endif