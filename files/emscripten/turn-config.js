// Optional settings for online play. Edit this file if two devices cannot find each other (for example a phone on mobile data and a computer).
//
// Why: the two devices connect directly. When both are on the same Wi-Fi, or behind simple routers, this works with the free helper servers built
// into the game. Phones on mobile data (and some strict networks) need a RELAY server that passes the data between the two devices. Free public
// relays are often down, so the game cannot depend on them.
//
// How to get a free relay (about 5 minutes): create a free account at https://www.metered.ca (the "TURN server" product, free plan), then either
//   A) copy the TURN address, user name and password from the dashboard into FH_ICE_SERVERS below, or
//   B) put the name of your Metered app and its API key into FH_METERED (the game then fetches fresh credentials by itself).
// The same file must be in both players' copies (the same ZIP). Do not put the file on a public page if you do not want others to use your relay.

// A) fixed servers, for example:
// window.FH_ICE_SERVERS = [{ urls: ['turn:YOURNAME.relay.metered.ca:80', 'turns:YOURNAME.relay.metered.ca:443?transport=tcp'], username: 'USER', credential: 'PASSWORD' }];
window.FH_ICE_SERVERS = [];

// B) Metered account, for example:
// window.FH_METERED = { app: 'yourapp', apiKey: 'yourapikey' };
window.FH_METERED = null;
