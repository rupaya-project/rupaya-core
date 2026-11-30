# Running an onion mirror

An onion mirror serves releases, `SPEC.md` and chain bundles over Tor. It has no domain name to
seize and no server address to block, and readers stay anonymous. Anyone can run one; the files
are trusted because of their signatures (`contrib/release/verify-sigs.sh`), not because of where
they came from.

1. Put the verified release directory, `SPEC.md` and any chain bundles in one folder, for example
   `/srv/rupaya`. Check them first: `contrib/release/verify-sigs.sh /srv/rupaya/<release>`.
2. Serve that folder on localhost only, read-only:

   ```bash
   cd /srv/rupaya && python3 -m http.server 8080 --bind 127.0.0.1
   ```

   (Any static file server works; it must listen on 127.0.0.1, never on a public address.)
3. Add an onion service to Tor's `torrc` and restart Tor:

   ```text
   HiddenServiceDir /var/lib/tor/rupaya-mirror/
   HiddenServicePort 80 127.0.0.1:8080
   ```

4. Your mirror's address is in `/var/lib/tor/rupaya-mirror/hostname`. Publish it next to the
   magnet link and IPFS CID from `publish.sh`. Keep the `HiddenServiceDir` private key backed up:
   it is the mirror's identity.

Readers open the address in Tor Browser, or fetch with `torsocks curl`. A Rupaya node can also
serve the chain itself over Tor (`rupxd -proxy=... -externaladdr=<onion>`), so a new node can sync
with no website and no clearnet at all.
