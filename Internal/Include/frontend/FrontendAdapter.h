// ═══════════════════════════════════════════════════════════════════
// FrontendAdapter.h
//
// Translation layer between the old FrontendMessage protocol
// (what your frontend sends) and the new plugin-based engine
// (what your .so strategies expect).
//
// Usage:
//   FrontendAdapter adapter;
//   adapter.init(plugin_manager);  // give it access to loaded plugins
//
//   // In your socket read loop:
//   FrontendMessage msg;
//   recv(fd, &msg, sizeof(msg), 0);
//   adapter.handle(msg, frontend_fd);
//
// The adapter:
//   1. Receives FrontendMessage from frontend (unchanged protocol)
//   2. Translates to plugin fn_table calls
//   3. Maintains platform state (active, iter, stop, token routing)
//   4. Sends FrontendMessage ACKs back to frontend
// ═══════════════════════════════════════════════════════════════════

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <set>
#include <map>
#include <unordered_map>
#include <functional>

// Your existing headers
#include "FrontendMessages.h"      // FrontendMessage, FrontendMessageType
#include "FrontendEnums.h"        // RequestStatus, StatusReason, UpdateReason
#include "BasicTypes.h"           // LegData, StrategyKind, MAX_PORTFOLIOS, etc.
#include "StrategyParams.h"       // StrategyParamsFrontend
#include "OrderStructs.h"         // OrderMessage, Leg, Trade
#include "strategy_sdk.h"         // StrategyFnTable, PlatformAPI, MarketEvent, etc. Internal/Include/sdk/strategy_sdk.h


// ═══════════════════════════════════════════════════════════════════
// TYPE ID MAPPING
// ═══════════════════════════════════════════════════════════════════

static inline uint32_t strategy_kind_to_type_id(StrategyKind kind) {
    switch (kind) {
        case StrategyKind::CONREV_IOC:  return 1;
        case StrategyKind::CONREV_BID:  return 2;
        case StrategyKind::BOX_2_1_1:   return 3;
        case StrategyKind::BOX_1_1_1_1: return 4;
        case StrategyKind::INDEX_ARB:   return 5;
        default:                        return 0;
    }
}

static inline StrategyKind type_id_to_strategy_kind(uint32_t type_id) {
    switch (type_id) {
        case 1: return StrategyKind::CONREV_IOC;
        case 2: return StrategyKind::CONREV_BID;
        case 3: return StrategyKind::BOX_2_1_1;
        case 4: return StrategyKind::BOX_1_1_1_1;
        case 5: return StrategyKind::INDEX_ARB;
        default: return StrategyKind::UNKNOWN;
    }
}


// ═══════════════════════════════════════════════════════════════════
// PLUGIN REGISTRY (reference to your plugin loader)
// ═══════════════════════════════════════════════════════════════════

struct StrategyPlugin {
    void*    dl_handle;
    uint32_t type_id;
    uint32_t (*get_type_id)();
    void*    (*create)(StrategyFnTable*);
    void     (*destroy_all)();
};


// ═══════════════════════════════════════════════════════════════════
// PORTFOLIO SLOT (plugin instance + function table)
// ═══════════════════════════════════════════════════════════════════

struct PortfolioSlot {
    bool            allocated = false;
    StrategyPlugin* plugin = nullptr;
    void*           strategy_handle = nullptr;
    StrategyFnTable fn_table = {};
    
    // State from old engine
    StrategyKind    kind = StrategyKind::UNKNOWN;
    uint8_t         leg_count = 0;
    LegData         legs[4] = {};
    bool            is_active = false;
    bool            is_iter_over = true;
    bool            stop_requested = false;
    bool            terminate = false;
    StaleStatus     stale_status = StaleStatus::NOT_STALE;
};


// ═══════════════════════════════════════════════════════════════════
// FRONTEND ADAPTER
// ═══════════════════════════════════════════════════════════════════

class FrontendAdapter {
public:
    FrontendAdapter() = default;

    // ─── Initialization ──────────────────────────────────────
    
    // Set the platform context and API (your engine's `this` pointer + API table)
    void set_platform(PlatformContext* ctx, const PlatformAPI* api) {
        m_ctx = ctx;
        m_api = api;
    }

    // Register a loaded plugin (call after dlopen + dlsym)
    void register_plugin(StrategyPlugin* plugin) {
        if (plugin && plugin->type_id > 0) {
            m_plugins[plugin->type_id] = plugin;
        }
    }

    // Set callback for getting the frontend socket fd
    // (so adapter can send ACKs)
    void set_frontend_fd_getter(std::function<int()> getter) {
        m_get_frontend_fd = getter;
    }

    // Optional: set callback for order cancellation (ForceStop needs it)
    void set_cancel_order_fn(std::function<bool(uint16_t pf_id, uint32_t oms_order_id)> fn) {
        m_cancel_order = fn;
    }

    // ─── Main Dispatch ───────────────────────────────────────

    void handle(const FrontendMessage& msg) {
        switch (msg.msg_type) {
            case FrontendMessageType::Run:       handle_run(msg);        break;
            case FrontendMessageType::Edit:      handle_edit(msg);       break;
            case FrontendMessageType::Stop:      handle_stop(msg);       break;
            case FrontendMessageType::ForceStop: handle_forcestop(msg);  break;
            case FrontendMessageType::Remove:    handle_remove(msg);     break;
            default: break;
        }
    }

    // ─── Access to state (for market data routing, etc.) ─────
    
    PortfolioSlot& get_slot(uint16_t pf_id) { return m_slots[pf_id]; }
    const PortfolioSlot& get_slot(uint16_t pf_id) const { return m_slots[pf_id]; }

    // Get all portfolio IDs subscribed to a given token
    const std::set<uint16_t>& get_portfolios_for_token(uint32_t token) const {
        static const std::set<uint16_t> empty;
        auto it = m_token_to_portfolios.find(token);
        return (it != m_token_to_portfolios.end()) ? it->second : empty;
    }

    // Route a market event to all subscribed portfolios
    void dispatch_market_event(const MarketEvent* event) {
        auto it = m_token_to_portfolios.find(event->token);
        if (it == m_token_to_portfolios.end()) return;

        for (uint16_t pf_id : it->second) {
            auto& slot = m_slots[pf_id];
            if (!slot.allocated || !slot.is_active) continue;

            slot.is_iter_over = false;
            slot.fn_table.on_market_event(
                slot.strategy_handle, m_ctx, pf_id, event);
            slot.is_iter_over = true;

            // Check if delayed stop was requested
            if (slot.stop_requested && slot.is_iter_over) {
                complete_delayed_stop(pf_id);
            }
        }
    }

    // Route an order update to a specific portfolio
    void dispatch_order_update(uint16_t pf_id, const OrderUpdate* update) {
        auto& slot = m_slots[pf_id];
        if (!slot.allocated) return;

        slot.is_iter_over = false;
        slot.fn_table.on_order_update(
            slot.strategy_handle, m_ctx, pf_id, update);
        slot.is_iter_over = true;

        if (slot.stop_requested && slot.is_iter_over) {
            complete_delayed_stop(pf_id);
        }
    }

private:

    // ─── RUN (Add + Run combined) ────────────────────────────
    
    void handle_run(const FrontendMessage& msg) {
        uint16_t pf_id = msg.portfolio_id;
        auto& slot = m_slots[pf_id];

        StrategyKind kind = msg.add.strategy_kind;
        uint32_t type_id = strategy_kind_to_type_id(kind);

        // Find plugin
        StrategyPlugin* plugin = find_plugin(type_id);
        if (!plugin) {
            send_ack(FrontendMessageType::RunAck, pf_id, 
                     RequestStatus::NotRunned, StatusReason::NotExist);
            return;
        }

        // If not already allocated, create new instance
        if (!slot.allocated) {
            StrategyFnTable fn_table = {};
            void* handle = plugin->create(&fn_table);
            if (!handle) {
                send_ack(FrontendMessageType::RunAck, pf_id,
                         RequestStatus::NotRunned, StatusReason::NotExist);
                return;
            }
            slot.plugin = plugin;
            slot.strategy_handle = handle;
            slot.fn_table = fn_table;
            slot.allocated = true;
        }

        // Store metadata
        slot.kind = kind;
        slot.leg_count = msg.add.leg_count;
        std::memcpy(slot.legs, msg.add.legs, sizeof(slot.legs));

        // Register token → portfolio mapping (for market data routing)
        for (int i = 0; i < slot.leg_count; i++) {
            m_token_to_portfolios[slot.legs[i].symbol_token].insert(pf_id);
        }

        // Repack frontend params + legs into unified binary for the plugin
        uint8_t packed_params[512] = {};
        uint32_t packed_len = 0;
        repack_params(kind, msg.add.params, msg.add.legs, slot.leg_count,
                      packed_params, &packed_len);

        // Call on_add
        uint8_t response[4096] = {};
        uint32_t response_len = 0;
        int32_t ret = slot.fn_table.on_add(
            slot.strategy_handle, m_ctx, m_api, pf_id,
            packed_params, packed_len,
            response, &response_len);

        if (ret != 0) {
            send_ack(FrontendMessageType::RunAck, pf_id,
                     RequestStatus::NotRunned, StatusReason::NotExist);
            return;
        }

        // Call on_run
        response_len = 0;
        ret = slot.fn_table.on_run(
            slot.strategy_handle, m_ctx, pf_id,
            response, &response_len);

        // Update state
        slot.is_active = true;
        slot.stop_requested = false;
        slot.terminate = false;
        slot.is_iter_over = true;
        slot.stale_status = StaleStatus::NOT_STALE;

        // Send ACK
        send_ack(FrontendMessageType::RunAck, pf_id);
    }


    // ─── EDIT ────────────────────────────────────────────────

    void handle_edit(const FrontendMessage& msg) {
        uint16_t pf_id = msg.portfolio_id;
        auto& slot = m_slots[pf_id];

        if (!slot.allocated) {
            send_ack(FrontendMessageType::EditAck, pf_id,
                     RequestStatus::NotEdited, StatusReason::NotExist);
            return;
        }

        // Repack edit params (edit doesn't resend legs, reuse stored legs)
        uint8_t packed_params[512] = {};
        uint32_t packed_len = 0;
        repack_params(slot.kind, msg.edit.params, slot.legs, slot.leg_count,
                      packed_params, &packed_len);

        uint8_t response[4096] = {};
        uint32_t response_len = 0;
        slot.fn_table.on_edit(
            slot.strategy_handle, m_ctx, pf_id,
            packed_params, packed_len,
            response, &response_len);

        send_ack(FrontendMessageType::EditAck, pf_id);
    }


    // ─── STOP ────────────────────────────────────────────────

    void handle_stop(const FrontendMessage& msg) {
        uint16_t pf_id = msg.portfolio_id;
        auto& slot = m_slots[pf_id];

        if (!slot.allocated) {
            send_ack(FrontendMessageType::StopAck, pf_id,
                     RequestStatus::NotStopped, StatusReason::NotExist);
            return;
        }

        slot.stop_requested = true;

        if (slot.is_iter_over) {
            // Safe to stop immediately
            do_stop(pf_id);
            send_ack(FrontendMessageType::StopAck, pf_id,
                     RequestStatus::Stopped);
        } else {
            // Iteration in progress — delay stop
            send_ack(FrontendMessageType::StopAck, pf_id,
                     RequestStatus::NotStopped, StatusReason::IterationOn);
        }
    }


    // ─── FORCE STOP ──────────────────────────────────────────

    void handle_forcestop(const FrontendMessage& msg) {
        uint16_t count = msg.forcestop.sid_count;

        for (int i = 0; i < count && i < 10; i++) {
            uint16_t pf_id = msg.forcestop.sids[i];
            if (pf_id >= MAX_PORTFOLIOS) continue;

            auto& slot = m_slots[pf_id];
            if (!slot.allocated || !slot.is_active) continue;

            slot.stop_requested = true;

            if (!slot.is_iter_over) {
                // Can't stop mid-iteration — mark stale
                slot.stale_status = StaleStatus::FORCE_STOP;

                FrontendMessage status_update = {};
                status_update.msg_type = FrontendMessageType::StaleStatusUpdate;
                status_update.portfolio_id = pf_id;
                status_update.stale_status_update.status = StaleStatus::FORCE_STOP;
                send_raw(status_update);
            } else {
                do_stop(pf_id);
                
                // Cancel all open orders for this portfolio
                cancel_all_orders(pf_id);

                FrontendMessage ack = {};
                ack.msg_type = FrontendMessageType::ForceStopAck;
                ack.portfolio_id = pf_id;
                send_raw(ack);
            }
        }
    }


    // ─── REMOVE ──────────────────────────────────────────────

    void handle_remove(const FrontendMessage& msg) {
        uint16_t pf_id = msg.portfolio_id;
        auto& slot = m_slots[pf_id];

        if (!slot.allocated) {
            send_ack(FrontendMessageType::RemoveAck, pf_id,
                     RequestStatus::NotRemoved);
            return;
        }

        // Call plugin's on_remove
        uint8_t response[4096] = {};
        uint32_t response_len = 0;
        slot.fn_table.on_remove(
            slot.strategy_handle, m_ctx, pf_id,
            response, &response_len);

        // Unregister tokens
        for (int i = 0; i < slot.leg_count; i++) {
            auto it = m_token_to_portfolios.find(slot.legs[i].symbol_token);
            if (it != m_token_to_portfolios.end()) {
                it->second.erase(pf_id);
                if (it->second.empty()) {
                    m_token_to_portfolios.erase(it);
                }
            }
        }

        // Clear slot
        slot.allocated = false;
        slot.is_active = false;
        slot.terminate = true;
        slot.strategy_handle = nullptr;
        slot.plugin = nullptr;

        send_ack(FrontendMessageType::RemoveAck, pf_id,
                 RequestStatus::Removed);
    }


    // ═══════════════════════════════════════════════════════════
    // INTERNAL HELPERS
    // ═══════════════════════════════════════════════════════════

    // ─── Stop a portfolio (call plugin + update state) ───────
    
    void do_stop(uint16_t pf_id) {
        auto& slot = m_slots[pf_id];

        uint8_t response[4096] = {};
        uint32_t response_len = 0;
        slot.fn_table.on_stop(
            slot.strategy_handle, m_ctx, pf_id,
            response, &response_len);

        slot.is_active = false;

        // Unregister tokens so we stop getting market data
        for (int i = 0; i < slot.leg_count; i++) {
            auto it = m_token_to_portfolios.find(slot.legs[i].symbol_token);
            if (it != m_token_to_portfolios.end()) {
                it->second.erase(pf_id);
            }
        }
    }

    // ─── Complete a delayed stop (called after iteration ends) ─
    
    void complete_delayed_stop(uint16_t pf_id) {
        auto& slot = m_slots[pf_id];
        if (!slot.stop_requested || !slot.is_iter_over) return;

        do_stop(pf_id);

        // Send delayed stop ACK
        FrontendMessage ack = {};
        ack.msg_type = FrontendMessageType::StopAck;
        ack.portfolio_id = pf_id;
        ack.ack.req_status = RequestStatus::Stopped;
        send_raw(ack);
    }

    // ─── Cancel all open orders for a portfolio ──────────────
    
    void cancel_all_orders(uint16_t pf_id) {
        auto it = m_open_orders.find(pf_id);
        if (it == m_open_orders.end()) return;

        for (uint32_t oms_id : it->second) {
            if (m_cancel_order) {
                m_cancel_order(pf_id, oms_id);
            }
        }
        it->second.clear();
    }

    // ─── Track open orders (call when order is placed/filled) ─
    
public:
    void track_order(uint16_t pf_id, uint32_t oms_order_id) {
        m_open_orders[pf_id].insert(oms_order_id);
    }

    void untrack_order(uint16_t pf_id, uint32_t oms_order_id) {
        auto it = m_open_orders.find(pf_id);
        if (it != m_open_orders.end()) {
            it->second.erase(oms_order_id);
        }
    }

private:

    // ─── Find plugin by type_id ──────────────────────────────
    
    StrategyPlugin* find_plugin(uint32_t type_id) {
        auto it = m_plugins.find(type_id);
        return (it != m_plugins.end()) ? it->second : nullptr;
    }

    // ─── Send ACK to frontend ────────────────────────────────
    
    void send_ack(FrontendMessageType ack_type, uint16_t pf_id,
                  RequestStatus status = RequestStatus::Runned,
                  StatusReason reason = StatusReason::NotExist) {
        FrontendMessage ack = {};
        ack.msg_type = ack_type;
        ack.portfolio_id = pf_id;
        ack.ack.req_status = status;
        ack.ack.status_reason = reason;
        send_raw(ack);
    }

    void send_raw(const FrontendMessage& msg) {
        int fd = m_get_frontend_fd ? m_get_frontend_fd() : -1;
        if (fd != -1) {
            send(fd, &msg, sizeof(msg), MSG_DONTWAIT);
        }
    }

    // ═══════════════════════════════════════════════════════════
    // PARAMS REPACKING
    //
    // This is the core translation logic. The frontend sends:
    //   - Strategy-specific params (StrategyParamsFrontend union)
    //   - Legs array (LegData[4]) with tokens, strikes, etc.
    //
    // The Python plugin expects a SINGLE binary blob matching
    // its PARAMS_LAYOUT. The adapter combines params + legs
    // into one unified buffer.
    //
    // Each strategy kind has its own repack function because
    // each has different fields and different Python PARAMS_LAYOUT.
    // ═══════════════════════════════════════════════════════════

    void repack_params(
        StrategyKind kind,
        const StrategyParamsFrontend& params,
        const LegData legs[4],
        uint8_t leg_count,
        uint8_t* out,
        uint32_t* out_len
    ) {
        switch (kind) {
            case StrategyKind::CONREV_IOC:
                repack_conrev_ioc(params, legs, leg_count, out, out_len);
                break;
            case StrategyKind::CONREV_BID:
                repack_conrev_bid(params, legs, leg_count, out, out_len);
                break;
            case StrategyKind::BOX_2_1_1:
                repack_box_2_1_1(params, legs, leg_count, out, out_len);
                break;
            case StrategyKind::BOX_1_1_1_1:
                repack_box_1_1_1_1(params, legs, leg_count, out, out_len);
                break;
            case StrategyKind::INDEX_ARB:
                repack_index_arb(params, legs, leg_count, out, out_len);
                break;
            default:
                *out_len = 0;
                break;
        }
    }

    // ─── CONREV_IOC repack ───────────────────────────────────
    //
    // Frontend sends:
    //   params.CONREV_IOC: { con_flag, max_lots, sol, spread }
    //   legs[0].symbol_token = fut_token
    //   legs[1].symbol_token = call_token
    //   legs[2].symbol_token = put_token
    //   legs[1].strike_price = strike_price
    //
    // Python PARAMS_LAYOUT expects (packed, sequential):
    //   uint32_t fut_token
    //   uint32_t call_token
    //   uint32_t put_token
    //   uint32_t strike_price
    //   int32_t  max_lots
    //   int32_t  sol
    //   int32_t  spread_threshold  (spread cast to int — paise)
    //   bool     is_conversion     (con_flag)
    //
    // NOTE: Update the Python strategy's PARAMS_LAYOUT to match
    // whatever field order you define here. They must agree.

    void repack_conrev_ioc(
        const StrategyParamsFrontend& params,
        const LegData legs[4],
        uint8_t leg_count,
        uint8_t* out,
        uint32_t* out_len
    ) {
        size_t off = 0;
        auto write_u32 = [&](uint32_t v) { memcpy(out + off, &v, 4); off += 4; };
        auto write_i32 = [&](int32_t v)  { memcpy(out + off, &v, 4); off += 4; };
        auto write_bool = [&](bool v)    { out[off] = v ? 1 : 0; off += 1; };

        write_u32(legs[0].symbol_token);                           // fut_token
        write_u32(legs[1].symbol_token);                           // call_token
        write_u32(legs[2].symbol_token);                           // put_token
        write_u32(legs[1].strike_price);                           // strike_price
        write_i32(params.CONREV_IOC.max_lots);                     // max_lots
        write_i32(params.CONREV_IOC.sol);                          // sol
        write_i32(static_cast<int32_t>(params.CONREV_IOC.spread)); // spread_threshold
        write_bool(params.CONREV_IOC.con_flag);                    // is_conversion

        *out_len = off;
    }

    // ─── CONREV_BID repack ───────────────────────────────────
    //
    // Frontend sends:
    //   params.CONREV_BID: { con_flag, max_lots, sol, spread,
    //                        opp_check, diff, timer }
    //   legs same as CONREV_IOC
    //
    // Python PARAMS_LAYOUT (strategy must declare this):
    //   uint32_t fut_token
    //   uint32_t call_token
    //   uint32_t put_token
    //   uint32_t strike_price
    //   int32_t  max_lots
    //   int32_t  sol
    //   int32_t  spread_threshold
    //   bool     is_conversion
    //   int32_t  opp_check
    //   int32_t  diff            (spread threshold as int)
    //   int32_t  timer           (timeout as int)

    void repack_conrev_bid(
        const StrategyParamsFrontend& params,
        const LegData legs[4],
        uint8_t leg_count,
        uint8_t* out,
        uint32_t* out_len
    ) {
        size_t off = 0;
        auto write_u32 = [&](uint32_t v) { memcpy(out + off, &v, 4); off += 4; };
        auto write_i32 = [&](int32_t v)  { memcpy(out + off, &v, 4); off += 4; };
        auto write_bool = [&](bool v)    { out[off] = v ? 1 : 0; off += 1; };

        write_u32(legs[0].symbol_token);                            // fut_token
        write_u32(legs[1].symbol_token);                            // call_token
        write_u32(legs[2].symbol_token);                            // put_token

        // Strike price: check leg types like old engine does
        uint32_t strike = (legs[0].leg_type == LegType::Call || 
                           legs[0].leg_type == LegType::Put)
                          ? legs[0].strike_price
                          : legs[1].strike_price;
        write_u32(strike);                                          // strike_price

        write_i32(params.CONREV_BID.max_lots);                      // max_lots
        write_i32(params.CONREV_BID.sol);                           // sol
        write_i32(static_cast<int32_t>(params.CONREV_BID.spread));  // spread_threshold
        write_bool(params.CONREV_BID.con_flag);                     // is_conversion
        write_i32(params.CONREV_BID.opp_check);                     // opp_check
        write_i32(static_cast<int32_t>(params.CONREV_BID.diff));    // diff
        write_i32(static_cast<int32_t>(params.CONREV_BID.timer));   // timer

        *out_len = off;
    }

    // ─── BOX_2_1_1 repack ────────────────────────────────────
    //
    // Frontend sends:
    //   params.BOX_2_1_1: { max_lots, sol, flipBoxEnabled,
    //                       priceDifference, coverLegsTimeoutUs }
    //   legs[0..3] with strike_price + leg_type (Call/Put)
    //
    // Need to identify ITM/OTM tokens from strikes like old engine.
    // Python PARAMS_LAYOUT:
    //   uint32_t call_itm_token
    //   uint32_t put_otm_token
    //   uint32_t call_otm_token
    //   uint32_t put_itm_token
    //   uint32_t strike_difference
    //   uint32_t max_lots
    //   uint32_t sol
    //   bool     is_flip_box
    //   int32_t  price_difference
    //   int32_t  timer_ms

    void repack_box_2_1_1(
        const StrategyParamsFrontend& params,
        const LegData legs[4],
        uint8_t leg_count,
        uint8_t* out,
        uint32_t* out_len
    ) {
        // Find min/max strike
        uint32_t min_strike = UINT32_MAX, max_strike = 0;
        for (int i = 0; i < 4; i++) {
            if (legs[i].strike_price < min_strike) min_strike = legs[i].strike_price;
            if (legs[i].strike_price > max_strike) max_strike = legs[i].strike_price;
        }

        // Identify tokens by strike + type
        uint32_t call_itm = 0, put_otm = 0, call_otm = 0, put_itm = 0;
        for (int i = 0; i < 4; i++) {
            if (legs[i].leg_type == LegType::Call) {
                if (legs[i].strike_price == min_strike) call_itm = legs[i].symbol_token;
                else call_otm = legs[i].symbol_token;
            } else {
                if (legs[i].strike_price == min_strike) put_otm = legs[i].symbol_token;
                else put_itm = legs[i].symbol_token;
            }
        }

        size_t off = 0;
        auto write_u32 = [&](uint32_t v) { memcpy(out + off, &v, 4); off += 4; };
        auto write_i32 = [&](int32_t v)  { memcpy(out + off, &v, 4); off += 4; };
        auto write_bool = [&](bool v)    { out[off] = v ? 1 : 0; off += 1; };

        write_u32(call_itm);                                                    // call_itm_token
        write_u32(put_otm);                                                     // put_otm_token
        write_u32(call_otm);                                                    // call_otm_token
        write_u32(put_itm);                                                     // put_itm_token
        write_u32(max_strike - min_strike);                                     // strike_difference
        write_u32(params.BOX_2_1_1.max_lots);                                   // max_lots
        write_u32(params.BOX_2_1_1.sol);                                        // sol
        write_bool(params.BOX_2_1_1.flipBoxEnabled);                            // is_flip_box
        write_i32(static_cast<int32_t>(params.BOX_2_1_1.priceDifference));      // price_difference
        write_i32(static_cast<int32_t>(params.BOX_2_1_1.coverLegsTimeoutUs));   // timer_ms

        *out_len = off;
    }

    // ─── BOX_1_1_1_1 repack ─────────────────────────────────
    //
    // Frontend sends:
    //   params.BOX_1_1_1_1: { maxLots, sol, flipBoxEnabled,
    //     priceDifference, entry_leg, leg1SpreadThreshold,
    //     TimeoutUs, isOpportunity }
    //   legs[0..3] with strike_price + leg_type
    //
    // Python PARAMS_LAYOUT:
    //   uint32_t itm_call_token
    //   uint32_t otm_put_token
    //   uint32_t otm_call_token
    //   uint32_t itm_put_token
    //   uint32_t strike_diff
    //   uint32_t max_lots
    //   uint32_t sol
    //   bool     flip_box_enabled
    //   int32_t  price_difference
    //   uint8_t  entry_leg
    //   int32_t  leg1_spread_threshold
    //   int32_t  timeout_us
    //   bool     is_opportunity

    void repack_box_1_1_1_1(
        const StrategyParamsFrontend& params,
        const LegData legs[4],
        uint8_t leg_count,
        uint8_t* out,
        uint32_t* out_len
    ) {
        // Find min/max strike
        uint32_t min_strike = UINT32_MAX, max_strike = 0;
        for (int i = 0; i < 4; i++) {
            if (legs[i].strike_price < min_strike) min_strike = legs[i].strike_price;
            if (legs[i].strike_price > max_strike) max_strike = legs[i].strike_price;
        }

        uint32_t itm_call = 0, otm_put = 0, otm_call = 0, itm_put = 0;
        for (int i = 0; i < 4; i++) {
            if (legs[i].leg_type == LegType::Call) {
                if (legs[i].strike_price == min_strike) itm_call = legs[i].symbol_token;
                else otm_call = legs[i].symbol_token;
            } else if (legs[i].leg_type == LegType::Put) {
                if (legs[i].strike_price == min_strike) otm_put = legs[i].symbol_token;
                else itm_put = legs[i].symbol_token;
            }
        }

        size_t off = 0;
        auto write_u32 = [&](uint32_t v)  { memcpy(out + off, &v, 4); off += 4; };
        auto write_i32 = [&](int32_t v)   { memcpy(out + off, &v, 4); off += 4; };
        auto write_u8  = [&](uint8_t v)   { out[off] = v; off += 1; };
        auto write_bool = [&](bool v)     { out[off] = v ? 1 : 0; off += 1; };

        write_u32(itm_call);                                                        // itm_call_token
        write_u32(otm_put);                                                         // otm_put_token
        write_u32(otm_call);                                                        // otm_call_token
        write_u32(itm_put);                                                         // itm_put_token
        write_u32(max_strike - min_strike);                                         // strike_diff
        write_u32(params.BOX_1_1_1_1.maxLots);                                      // max_lots
        write_u32(params.BOX_1_1_1_1.sol);                                          // sol
        write_bool(params.BOX_1_1_1_1.flipBoxEnabled);                              // flip_box_enabled
        write_i32(static_cast<int32_t>(params.BOX_1_1_1_1.priceDifference));        // price_difference
        write_u8(params.BOX_1_1_1_1.entry_leg);                                     // entry_leg
        write_i32(static_cast<int32_t>(params.BOX_1_1_1_1.leg1SpreadThreshold));    // leg1_spread_threshold
        write_i32(static_cast<int32_t>(params.BOX_1_1_1_1.TimeoutUs));              // timeout_us
        write_bool(params.BOX_1_1_1_1.isOpportunity);                               // is_opportunity

        *out_len = off;
    }

    // ─── INDEX_ARB repack (placeholder) ──────────────────────
    
    void repack_index_arb(
        const StrategyParamsFrontend& params,
        const LegData legs[4],
        uint8_t leg_count,
        uint8_t* out,
        uint32_t* out_len
    ) {
        // TODO: Implement when Python INDEX_ARB strategy is written
        // INDEX_ARB has a basket_tokens_info array of 51 elements,
        // which needs special handling.
        *out_len = 0;
    }


    // ═══════════════════════════════════════════════════════════
    // MEMBER DATA
    // ═══════════════════════════════════════════════════════════

    PlatformContext* m_ctx = nullptr;
    const PlatformAPI* m_api = nullptr;

    // Plugin registry: type_id → plugin
    std::unordered_map<uint32_t, StrategyPlugin*> m_plugins;

    // Portfolio slots
    PortfolioSlot m_slots[MAX_PORTFOLIOS] = {};

    // Token → portfolio mapping (for market data routing)
    std::unordered_map<uint32_t, std::set<uint16_t>> m_token_to_portfolios;

    // Open orders per portfolio (for ForceStop cancellation)
    std::unordered_map<uint16_t, std::set<uint32_t>> m_open_orders;

    // Frontend socket fd getter
    std::function<int()> m_get_frontend_fd;

    // Order cancellation callback
    std::function<bool(uint16_t, uint32_t)> m_cancel_order;
};