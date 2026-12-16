#include "agent.h"

#include <stdio.h>

int test_ice_rtt_tracking(void) {
	const uint8_t first[STUN_TRANSACTION_ID_SIZE] = {1};
	const uint8_t second[STUN_TRANSACTION_ID_SIZE] = {2};
	const uint8_t third[STUN_TRANSACTION_ID_SIZE] = {3};
	agent_check_rtt_t sample = {0};
	agent_check_rtt_sent(&sample, first, 100, true);
	agent_check_rtt_received(&sample, second, 102);
	if (sample.measured || !sample.pending)
		return 1;
	agent_check_rtt_received(&sample, first, 104);
	agent_check_rtt_received(&sample, first, 120);
	if (!sample.measured || sample.milliseconds != 4 || sample.received_at != 104)
		return 2;
	agent_check_rtt_sent(&sample, second, 200, true);
	agent_check_rtt_sent(&sample, second, 700, true);
	agent_check_rtt_received(&sample, second, 710);
	agent_check_rtt_sent(&sample, third, 800, false);
	agent_check_rtt_received(&sample, third, 820);
	if (sample.milliseconds != 4 || sample.received_at != 104)
		return 3;

	// Exercise the actual locked snapshot getter with two independent ICE entries.
	static juice_agent_t agent;
	const timestamp_t now = current_timestamp();
	agent.state = JUICE_STATE_COMPLETED;
	agent.selected_pair = &agent.candidate_pairs[0];
	agent.entries[0].pair = &agent.candidate_pairs[0];
	agent.entries[0].check_rtt = sample;
	agent.entries[0].check_rtt.received_at = now;
	atomic_store(&agent.selected_entry, &agent.entries[0]);
	int rtt = -1, valid_for = 0;
	if (agent_get_selected_candidate_pair(&agent, NULL, NULL, &rtt, &valid_for) ||
	    rtt != 4 || valid_for <= 0)
		return 4;
	agent.selected_pair = &agent.candidate_pairs[1];
	if (agent_get_selected_candidate_pair(&agent, NULL, NULL, &rtt, &valid_for) ||
	    rtt != -1 || valid_for != 0)
		return 5;
	atomic_store(&agent.selected_entry, &agent.entries[1]);
	agent.entries[1].pair = &agent.candidate_pairs[1];
	if (agent_get_selected_candidate_pair(&agent, NULL, NULL, &rtt, &valid_for) || rtt != -1)
		return 6;
	agent_check_rtt_sent(&agent.entries[1].check_rtt, first, now, true);
	agent_check_rtt_received(&agent.entries[1].check_rtt, first, now);
	if (agent_get_selected_candidate_pair(&agent, NULL, NULL, &rtt, &valid_for) || rtt != 0)
		return 7;
	agent.entries[1].check_rtt.received_at = now - ICE_RTT_MAX_AGE - 1;
	if (agent_get_selected_candidate_pair(&agent, NULL, NULL, &rtt, &valid_for) ||
	    rtt != -1 || valid_for != 0)
		return 8;
	puts("ICE RTT tracking passed: transaction match, duplicates, retransmissions, path changes and expiry");
	return 0;
}
