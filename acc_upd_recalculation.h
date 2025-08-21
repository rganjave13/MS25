#ifndef __ACC_UPD_CALCULATION_H__
#define __ACC_UPD_CALCULATION_H__

#include "common.h"
#include "formula.h"
#include "acc_flt_tree_up_calculation.h"

class AccUpdCalculation
{
public:

	static void ConvertByCurrency(AccFlt *new_acct, const char* prev_currency)
	{
		
		double x_rate = 1;
		DBMGR_RMS->GetCurrencyTable()->SelectAskByCurrencyPair(x_rate,prev_currency,new_acct->currency);
		
		new_acct->account_value  = new_acct->account_value * x_rate;
		new_acct->cash_balance  = new_acct->cash_balance * x_rate;
	    new_acct->cash_balance_bf  = new_acct->cash_balance_bf * x_rate;
		new_acct->buy_exposure = new_acct->buy_exposure * x_rate;
		new_acct->sell_exposure = new_acct->sell_exposure * x_rate;
		new_acct->est_trans_cost = new_acct->est_trans_cost * x_rate;
		new_acct->equity_realized_pl = new_acct->equity_realized_pl * x_rate;
		new_acct->equity_unrealized_pl = new_acct->equity_unrealized_pl * x_rate;
		new_acct->margin_realized_pl = new_acct->margin_realized_pl * x_rate;
		new_acct->margin_unrealized_pl = new_acct->margin_unrealized_pl * x_rate;
		new_acct->est_closing_cost = new_acct->est_closing_cost * x_rate;
		new_acct->transaction_not_booked = new_acct->transaction_not_booked * x_rate;
		new_acct->deposit_withdraw = new_acct->deposit_withdraw * x_rate;
		new_acct->equity_order = new_acct->equity_order * x_rate;
		new_acct->collateral_haircut = new_acct->collateral_haircut * x_rate;
		new_acct->margin_requirement = new_acct->margin_requirement * x_rate;
		new_acct->equity_position_value = new_acct->equity_position_value * x_rate;
	}

	static bool Run(int4 line, const char* prev_currency, RMSRcdDistriProxy broadcast)
	{
		Iterator<AccountFilter> acc_flt_iter(DBMGR_RMS->GetEngine());
		if(DBMGR_RMS->GetAccountFilterTable()->SelectByLine(acc_flt_iter, line) <= 0)
		{
			RMSLogError(CALC_INVALID_LINE_REF, line);
			return false;
		}
		AccFlt *acc_flt = acc_flt_iter.First();
		AccFltFormula::BasicCalculate(acc_flt);

		// The invalidation of leaf account filter will cause the position::mm_and_cash invalidated,
		// instrument filter is not affected.
		if(acc_flt->IsAccount())
		{
			AccFltPair cur_acc_flt_pair(true, acc_flt);

			Iterator<Pos> pos_iter(DBMGR_RMS->GetEngine());
			//DBMGR_RMS->GetPositionsTable()->SelectByAccNClt(pos_iter, AccNClt(acc_flt->account, acc_flt->client_id));
			//HASHKEYTYPEC Searchkey = HashHelper::GetHashKey(acc_flt->account, acc_flt->client_id);
			ImdbHelper::KeyHelper keyhelper;
			ImdbHelper::KeyType Searchkey = keyhelper.GetKey(acc_flt->account, acc_flt->client_id);

			DBMGR_RMS->GetPositionsTable()->SelectByHashKeyAccNClt(pos_iter, Searchkey);
			for(Positions *cur_pos = pos_iter.First(); cur_pos != NULL; cur_pos = pos_iter.Next())
			{
				Iterator<InstrumentFilter> leaf_ins_iter(DBMGR_RMS->GetEngine());
				if(DBMGR_RMS->SelectLeafInsFlt(leaf_ins_iter, acc_flt->line, 
					cur_pos->product, cur_pos->exchange, cur_pos->instrument) <= 0)
					continue;
				Iterator<Ins> ins_iter(DBMGR_RMS->GetEngine());

				//HASHKEYTYPEC key = HashHelper::GetHashKey(cur_pos->instrument, cur_pos->exchange, cur_pos->product);
				ImdbHelper::KeyHelper keyhelper;
				ImdbHelper::KeyType key = keyhelper.GetKey(cur_pos->instrument, cur_pos->exchange, cur_pos->product);

				//if(DBMGR_RMS->GetInstrumentTable()->SelectByInsNXchgNPrd(ins_iter, 
					//InsNXchgNPrd(cur_pos->instrument, cur_pos->exchange, cur_pos->product)) <= 0)
				if(DBMGR_RMS->GetInstrumentTable()->SelectByHashKeyInsNXchgNPrd(ins_iter, 
					InstrumentTable::HashKey(key)) <= 0)
					continue;

				Positions old_pos = *cur_pos;
				PosFormula::Calculate(cur_pos, *acc_flt,  *leaf_ins_iter.First(), *ins_iter.First());
				if(!pos_iter.Update())
				{
					RMSLogError(POS_CREATION_FAILURE, cur_pos->position_id);
					continue;
				}
				broadcast.BroadcastPos(cur_pos);

				PosInfo pos_param;
				if(!CreatePosInfo(pos_param, acc_flt, &old_pos))
					continue;
				AccFltFormula::RemovePosition(cur_acc_flt_pair.new_, pos_param);

				pos_param.Replace(cur_pos);
				AccFltFormula::AddPosition(cur_acc_flt_pair.new_, pos_param);
			}

			if(!acc_flt_iter.Update())
			{
				RMSLogError(ACC_FLT_UPDATE_FAILURE, acc_flt->path, acc_flt->client_id, acc_flt->account);
				return false;
			}
			broadcast.BroadcastAccFlt(cur_acc_flt_pair.new_);

			AccFltTreeUpCalculation::Run(cur_acc_flt_pair, InsFltPair(), broadcast);
		}
		else
		{
			if(!acc_flt_iter.Update())
			{
				RMSLogError(ACC_FLT_UPDATE_FAILURE, acc_flt->path, acc_flt->client_id, acc_flt->account);
				return false;
			}
			broadcast.BroadcastAccFlt(acc_flt);
		}


		if(strcmp(acc_flt->currency,prev_currency) != 0 )
		{
			ConvertByCurrency(acc_flt,prev_currency);
			
			if(!acc_flt_iter.Update())
			{
				RMSLogError(ACC_FLT_UPDATE_FAILURE, acc_flt->path, acc_flt->client_id, acc_flt->account);
				return false;
			}
			broadcast.BroadcastAccFlt(acc_flt);
		}

		return true;
	}

private:
	AccUpdCalculation() {}
	~AccUpdCalculation() {}
};

#endif