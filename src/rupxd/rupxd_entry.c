/* rupxd's entry point: the daemon lives in main.c (rupxd_main), shared with the mobile bridge. */
#include "node.h"

int main(int argc, char **argv) { return rupxd_main(argc, argv); }
