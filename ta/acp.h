/*
 * ta/acp.h - ttra as an agent for a host: the Agent Client Protocol's
 * agent side ("ttra --acp"). The host starts ttra, sends prompts, and
 * gets the answer, the tool calls and the questions back as messages;
 * files and commands go through the host where it offers to take them.
 * See ta/DESIGN.md section 3.
 */
#ifndef TA_ACP_H
#define TA_ACP_H

#include "settings.h"

namespace ta {

/* Serve one host on these descriptors until it closes its end. Returns
 * the process's exit status. */
int acp_serve(const Settings& settings, int in_fd, int out_fd);

} /* namespace ta */

#endif
