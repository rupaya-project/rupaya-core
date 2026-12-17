/* rupx-cli's entry point: the command line lives in main.c (rupx_cli_main), shared with the mobile bridge. */
#include "mine.h"

int main(int argc, char **argv) { return rupx_cli_main(argc, argv); }
