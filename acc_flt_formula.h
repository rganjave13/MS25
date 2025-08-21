#ifndef __ACC_FLT_FORMULA_H__
#define __ACC_FLT_FORMULA_H__

#include <assert.h>
#include "rms_tbls.h"
#include "rms_imdb_mgr.h"
#include "trade_info.h"
#include "cash_im_data.h"

using namespace mercury::fastdb;

class PosKey
{
	public:
	PosKey():product(NULL), exchange(NULL), instrument(NULL),trade_date(NULL),side(0){}

	PosKey(const char *  product, 
		const char * exchange, const char * instrument,const char * trade_date,int side)
	{
		this->product=product;
		this->exchange=exchange;
		this->instrument=instrument;
		this->trade_date=trade_date;
		this->side=side;
	}
	~PosKey(){}
	DBSTR(product, 10);
	DBSTR(exchange, 6);
	DBSTR(instrument, 10);
	DBSTR(trade_date, 20);
	int1 side;
	bool operator<(const PosKey& right) const
    {	
		if ( strcmp(product,right.product )==0) 
		{
			if( strcmp(exchange,right.exchange )==0)
			{
				if ( strcmp(instrument,right.instrument )==0)
				{
					if (strcmp(trade_date,right.trade_date)==0)
					{	
						if(side == right.side)
							return false;
						else
							return side < right.side;
					}
					else 
						return strcmp(trade_date,right.trade_date)<0;
				}
				else 
					return strcmp(instrument,right.instrument)<0;
			}
				else
					return strcmp(exchange,right.exchange)<0;
		}
		else
			return strcmp(product,right.product)<0;
	}
};
struct PosMapdata
{
	PosMapdata():value(0),qty(0),avg_px(0),bid(0),ask(0),contract_size(0){}
	real8 value;
	real8 qty;
	real8 avg_px;
	real8 bid;
	real8 ask;
	real8 contract_size;
};

struct find_byPos
{
  find_byPos( PosKey pos_key ) : pos_key_(pos_key) {}
  bool operator()( const std::pair<PosKey,PosMapdata>& rhs ) const 
  {
	if((rhs.first.side < pos_key_.side || rhs.first.side > pos_key_.side) &&
	  ( strcmp(rhs.first.product,pos_key_.product )==0) &&
	  ( strcmp(rhs.first.exchange,pos_key_.exchange )==0) &&
	  ( strcmp(rhs.first.instrument,pos_key_.instrument )==0) )
	{
		if(rhs.first.side == Pos::kSideLong && pos_key_.side== Pos::kSideShort)
		{
			if( (strcmp(rhs.first.trade_date,pos_key_.trade_date)==0) ||
			    (strcmp(rhs.first.trade_date,pos_key_.trade_date)<0))
				return true;
		}
		else if(rhs.first.side == Pos::kSideShort && pos_key_.side== Pos::kSideLong)
		{
			if( (strcmp(rhs.first.trade_date,pos_key_.trade_date)==0) ||
				(strcmp(rhs.first.trade_date,pos_key_.trade_date)>0))
				return true;
		}
	}
	return false;
  }
private:
	PosKey pos_key_;
};
/*
struct find_byAcct
{
  find_byAcct( PosKey pos_key ) : pos_key_(pos_key) {}
  bool operator()( const std::pair<PosKey,PosMapdata>& rhs ) const 
  {
	if ( strcmp(rhs.first.client_id,pos_key_.client_id )==0) 
	{
		if ( strcmp(rhs.first.trading_acct,pos_key_.trading_acct)==0 ) 
			return true;
	}
	return false;
  }							
private:
	PosKey pos_key_;
};
*/
typedef std::map<PosKey,PosMapdata> PosKeyMap;

class AccFltFormula
{
public:
	static void Reset(AccFlt *acc_flt,bool is_init=false);

	static void FullCalculateUsingOrderAndPosition(AccFlt *acc_flt, IteratorBase<Ord> &ord_iter, IteratorBase<Pos> &pos_iter,bool is_init=false, bool full_or_delta_import=true);

	static void FullCalculate(AccFlt *acc_flt,bool is_init=false, bool full_or_delta_import=true);

	static void AddOrder(AccFlt *acc_flt, const OrdInfo &p);
	static void RemoveOrder(AccFlt *acc_flt, const OrdInfo &p);
	
	// add/remove position from account filter
	static void AddPosition(AccFlt *acc_flt, const PosInfo &p,bool is_init=false,PosKeyMap &t=PosKeyMap());
	static void RemovePosition(AccFlt *acc_flt, const PosInfo &p,bool is_init=false);
	static void RevertPLAndExposureBeforeAddingNewPosition(AccFlt *acc_flt, const PosInfo &p, const Pos* old_pos,bool is_init=false);
	
	// add/remove child account filter, for tree up calculation
	static void AddChildValue(AccFlt *acc_flt, const AccFlt *child);
	static void RemoveChildValue(AccFlt *acc_flt, const AccFlt *child);

	static void BasicCalculate(AccFlt *acc_flt);
	static void CalculateNet(AccFlt* acc_flt,PosKeyMap &t=PosKeyMap(), bool full_or_delta_import=true);
	static void CalculateIntraday(AccFlt *acc_flt, const PosInfo &p, bool countInThisPos,real8 sign);
	static double GetExchangeRate(const char* src, const char* dest);	

private:
	static void FullCalculateUsingAllChildren(AccFlt *acc_flt);

	static void UpdateCalculate(AccFlt *acc_flt, const PosInfo &p, bool positive,bool is_init=false,PosKeyMap &t=PosKeyMap());

	static void UpdateChild(AccFlt *acc_flt, const AccFlt *child, bool positive);

	static void UpdateOrder(AccFlt *acc_flt, const OrdInfo &p, bool positive);

	static void CalculateAvgPx(AccFlt *acc_flt, const PosInfo &p, bool countInThisPos,
		real8 &long_qty, real8 &long_avg_px, real8 &short_qty, real8 &short_avg_px);
	
	static void CalculateNetExposure(AccFlt *acc_flt, const PosInfo &p, bool countInThisPos, real8 sign);
	static void AddIntradayPLAndExposure(AccFlt *acc_flt, const PosInfo &p, bool countInThisPos, real8 sign,PosKeyMap &t=PosKeyMap());
	
	static real8 GetPosValue(const Pos* pos);
	static real8 GetPosQty(const Pos* pos);
};

#endif