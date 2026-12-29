# Local network play

Race another PC or Steam Deck on your home network, from the game's own Multiplayer menu.
It is **experimental** and off until you switch it on. It is made for two players so far.
Testers are wanted.

## How to

1. Both need **the same version** of Daytona USA and the same home network, by cable or Wi-Fi.
2. On both: press F4, open **Network play** and switch on "Play on the home network".
3. One of you: Multiplayer, Create Match, OK.
4. The other: Multiplayer, Quick Match. The race is in the list; choose it.
5. In the lobby press Start on both, or wait for the clock.

The game has no pause in such a race. To leave one, quit the game (F4, Quit); the others are told
"Disconnected from other players." and get back to their menu. In the lobby, B leaves.

## The Windows Firewall

Windows asks once, when you make or look for a race. Choose **Allow**.

If Windows has your home network down as a *Public* network, tick "Public networks" in that box
too. Otherwise the other PC finds nothing. Settings, Network & internet says which one yours is.

A Steam Deck does not ask anything.

## When they do not find each other

- Look at "Now" on the page Network play, on both. It shows the address in use, or what is
  wrong.
- A PC with both cable and Wi-Fi may use the wrong one: pick it under "Addresses and ports".
- Some routers keep Wi-Fi devices apart. Then type the other's address under "Addresses and
  ports", on both. A PC with an address typed in plays with that one only. For more than one, write them into
  `lan_peer` in `daytona.ini`, with commas between.
- A message about versions means just that: update the older one.

## When the connection is bad

- Late or lost packets do not stop a race. Between two packets the other car drives on by itself, and goes to its right
  place with the next one. After a gap of a few seconds that is a jump, and cars that seemed apart may have touched.
- After about five seconds without the other one the race ends for both.
- A PC that cannot hold 60 pictures a second drives slower than the other one: the race clock is the same for both.
  With `refresh_rate = 90` under `[Display]` in `daytona.ini` (or "Frame rate", "Match the display", on a screen faster
  than 60) it leaves out pictures instead, and its car keeps its speed down to about 30 pictures a second.

## In daytona.ini

```ini
[Network]
lan = false              ; true switches it on
lan_name =               ; up to 15 letters; empty = Player and a number
lan_address = auto       ; or one of this PC's own addresses
lan_peer =               ; the other's address, several with commas; empty = they find each other
lan_port_offset = 30000  ; UDP 31000 to 31002; the same on every PC
```

## Only at home

This is for people you know, on your own network. Only home addresses are accepted, and a packet
that is not what the game expects is dropped. But nothing is encrypted, and somebody on the same
network could pretend to be a player. Do not open ports for it in your router.

No console can take part, and neither can an emulator: the packets are this port's own.
