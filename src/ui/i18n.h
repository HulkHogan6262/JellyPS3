#pragma once

#define JELLYPS3_STRINGS(X)                                                                    \
  X(Tagline, "Bring Jellyfin to your PlayStation 3", "Jellyfin sur votre PlayStation 3")       \
  X(TabSystem, "System", "Système")                                                            \
  X(TabNetwork, "Network", "Réseau")                                                          \
  X(TabAccount, "Account", "Compte")                                                           \
  X(TabStorage, "Storage", "Stockage")                                                         \
  X(TabVideo, "Video", "Vidéo")                                                                \
  X(TabPad, "Controller", "Manette")                                                           \
  X(Resolution, "Video output", "Sortie vidéo")                                                \
  X(FrameRate, "Frame rate", "Images par seconde")                                             \
  X(MainMemory, "Main memory in use", "Mémoire principale utilisée")                           \
  X(VideoMemory, "Video memory in use", "Mémoire graphique utilisée")                          \
  X(Entropy, "Secure random source", "Source aléatoire sûre")                                  \
  X(Launches, "Launches (stored on disk)", "Lancements (enregistré sur disque)")               \
  X(Language, "Language", "Langue")                                                            \
  X(LanguageName, "English", "Français")                                                       \
  X(Location, "Location", "Emplacement")                                                       \
  X(FreeSpace, "Free space", "Espace libre")                                                   \
  X(Folders, "Application folders", "Dossiers de l'application")                               \
  X(WriteTest, "Write", "Écriture")                                                            \
  X(ReadTest, "Read back", "Relecture")                                                        \
  X(AtomicTest, "Safe file replacement", "Remplacement sûr de fichier")                        \
  X(Checking, "Checking...", "Vérification...")                                                \
  X(Ok, "OK", "OK")                                                                            \
  X(Failed, "Failed", "Échec")                                                                 \
  X(Unavailable, "Not available", "Non disponible")                                            \
  X(PadConnected, "Press any button", "Appuyez sur une touche")                                \
  X(PadMissing, "No controller connected", "Aucune manette connectée")                         \
  X(Cache, "Poster cache", "Cache des affiches")                                               \
  X(CacheImages, "images", "images")                                                           \
  X(HintClear, "Clear the cache", "Vider le cache")                                            \
  X(HintSize, "Cache size", "Taille")                                                          \
  X(BtnArrows, "Left / Right", "Gauche / Droite")                                              \
  X(HintTabs, "Tab", "Onglet")                                                \
  X(HintLanguage, "Language", "Langue")                                                        \
  X(HintRetest, "Run the check again", "Relancer la vérification")                             \
  X(HintCheck, "Check the server", "Vérifier le serveur")                                      \
  X(HintServer, "Change the address", "Modifier l'adresse")                                    \
  X(BtnSquare, "Square", "Carré")                                                              \
  X(NetConnection, "Console connection", "Connexion de la console")                            \
  X(NetConnected, "Connected", "Connectée")                                                    \
  X(NetDisconnected, "Not connected", "Non connectée")                                         \
  X(NetAuthorities, "Trusted certificate authorities", "Autorités de certification reconnues") \
  X(NetExtraCa, "+ yours", "+ la vôtre")                                                       \
  X(NetServer, "Server address", "Adresse du serveur")                                         \
  X(NetNoServer, "None yet", "Aucune pour l'instant")                                          \
  X(NetResult, "Answer", "Réponse")                                                            \
  X(NetEncryption, "Encryption", "Chiffrement")                                                \
  X(NetNoEncryption, "None: readable on your network", "Aucun : lisible sur votre réseau")     \
  X(NetTime, "Response time", "Temps de réponse")                                              \
  X(NetNotJellyfin, "Not a Jellyfin server", "Ce n'est pas un serveur Jellyfin")               \
  X(NetBadAddress, "This address is not valid", "Cette adresse n'est pas valide")              \
  X(NetKeyboardTitle, "Server address (https://...)", "Adresse du serveur (https://...)")      \
  X(ErrRequest, "This address is not valid", "Cette adresse n'est pas valide")                 \
  X(ErrInsecure, "Refused: without encryption, only a local server is allowed",                \
    "Refusé : sans chiffrement, seul un serveur local est permis")                             \
  X(ErrDns, "Server name not found", "Nom de serveur introuvable")                             \
  X(ErrConnect, "The server cannot be reached", "Serveur injoignable")                         \
  X(ErrTimeout, "The server takes too long to answer", "Le serveur met trop de temps à répondre") \
  X(ErrTls, "No secure connection possible (TLS 1.2 needed)",                                  \
    "Connexion sécurisée impossible (TLS 1.2 requis)")                                         \
  X(ErrCertificate, "The server's certificate is not valid", "Le certificat du serveur n'est pas valide") \
  X(ErrClock, "Check the date and time of the console", "Vérifiez la date et l'heure de la console") \
  X(ErrProtocol, "The connection was interrupted", "La connexion a été interrompue")           \
  X(HintVideo, "Test the decoder", "Tester le décodeur")                                       \
  X(VidIntro, "Measures how fast this console decodes H.264, or plays a 1080p clip with sound.",        \
    "Mesure la vitesse de décodage H.264 de la console, ou lit un extrait 1080p avec du son.")  \
  X(VidRunning, "Decoding... a few seconds.", "Décodage... quelques secondes.")                \
  X(Vid720, "H.264 720p, 4 Mbit/s", "H.264 720p, 4 Mbit/s")                                    \
  X(Vid1080, "H.264 1080p, 10 Mbit/s", "H.264 1080p, 10 Mbit/s")                               \
  X(VidFps, "pictures per second", "images par seconde")                                       \
  X(VidSlowest, "slowest:", "la plus lente :")                                      \
  X(VidExact, "Compared with the reference decoder", "Comparaison au décodeur de référence")   \
  X(VidExactYes, "identical", "identique")                                                     \
  X(VidExactNo, "different", "différent")                                                      \
  X(VidMemory, "Memory: decoder / still free", "Mémoire : décodeur / encore libre")            \
  X(VidNoDecoder, "No decoder on this machine", "Pas de décodeur sur cette machine")           \
  X(VidNoClip, "Test file missing", "Fichier de test absent")                                  \
  X(VidNoMemory, "Not enough memory", "Mémoire insuffisante")                                  \
  X(VidOpen, "The decoder did not open", "Le décodeur ne s'ouvre pas")                         \
  X(VidDecode, "Decoding error", "Erreur de décodage")                                         \
  X(VidPictures, "Pictures are missing", "Des images manquent")                                \
  X(HintPlayClip, "Play 1080p", "Lire en 1080p")                                               \
  X(PlayResult, "Last playback", "Dernière lecture")                                           \
  X(PlayShown, "Pictures shown", "Images affichées")                                           \
  X(PlayGaps, "sound gaps", "coupures du son")                                                 \
  X(PlaySilent, "no sound", "pas de son")                                                      \
  X(PlayDropped, "dropped", "perdues")                                                         \
  X(HintPlay, "Play", "Lire")                                                                  \
  X(HintRefresh, "Refresh", "Actualiser")                                                      \
  X(PlayWait, "Loading...", "Chargement...")                                                   \
  X(PlayLost, "Connection lost, trying again...", "Connexion perdue, nouvel essai...") \
  X(PlayWaits, "waits", "attentes")                                                            \
  X(Keyboard, "Keyboard", "Clavier")                                                           \
  X(ErrKeyboard, "The console refused to open it", "La console a refusé de l'ouvrir")          \
  X(ErrCancelled, "Cancelled", "Annulé")                                                       \
  X(ErrRedirect, "The server sends elsewhere: enter its final address",                        \
    "Le serveur renvoie ailleurs : saisissez son adresse finale")                              \
  X(ErrCredentials, "Wrong user name or password", "Nom ou mot de passe incorrect")            \
  X(ErrSession, "The session has ended, sign in again", "La session a pris fin, reconnectez-vous") \
  X(ErrNoQuickConnect, "Quick Connect is turned off on this server",                           \
    "Quick Connect est désactivé sur ce serveur")                                              \
  X(ErrCodeExpired, "The code has expired", "Le code a expiré")                                \
  X(ErrServer, "Unexpected answer from the server", "Réponse inattendue du serveur")           \
  X(HintQuick, "Quick Connect", "Quick Connect")                                               \
  X(HintPassword, "Password", "Mot de passe")                                                  \
  X(HintMeasure, "Measure speed", "Mesurer le débit")                                          \
  X(HintSignOut, "Sign out", "Se déconnecter")                                                 \
  X(HintCancel, "Cancel", "Annuler")                                                           \
  X(BtnCircle, "Circle", "Rond")                                                               \
  X(AccNeedServer, "First enter a server address in the Network tab.",                         \
    "Saisissez d'abord l'adresse d'un serveur dans l'onglet Réseau.")                          \
  X(AccUser, "User", "Utilisateur")                                                            \
  X(AccSignedOut, "Not signed in", "Non connecté")                                             \
  X(AccUnverified, "server not reached", "serveur non joint")                                  \
  X(AccState, "State", "État")                                                                 \
  X(AccConnecting, "Connecting...", "Connexion...")                                            \
  X(AccMeasuring, "Measuring...", "Mesure en cours...")                                        \
  X(AccNameTitle, "User name", "Nom d'utilisateur")                                            \
  X(AccPasswordTitle, "Password", "Mot de passe")                                              \
  X(AccQuick1, "On a device already signed in to Jellyfin, open your profile,",                \
    "Sur un appareil déjà connecté à Jellyfin, ouvrez votre profil,")                          \
  X(AccQuick2, "choose Quick Connect and enter this code.", "choisissez Quick Connect et entrez ce code.") \
  X(AccDownload, "Download from the server", "Téléchargement depuis le serveur")               \
  X(AccAes128, "Decryption AES-128-GCM", "Déchiffrement AES-128-GCM")                          \
  X(AccAes256, "Decryption AES-256-GCM", "Déchiffrement AES-256-GCM")                          \
  X(AccChacha, "Decryption ChaCha20-Poly1305", "Déchiffrement ChaCha20-Poly1305")              \
  X(BtnCross, "Cross", "Croix")                                                                \
  X(ShelfLibraries, "Libraries", "Bibliothèques") \
  X(ShelfResume, "Continue watching", "Reprendre") \
  X(ShelfNextUp, "Next up", "À suivre") \
  X(ShelfLatest, "Recently added", "Ajouts récents") \
  X(ToWatch, "to watch", "à voir") \
  X(Watched, "Watched", "Vu") \
  X(Nothing, "Nothing here yet.", "Rien ici pour l'instant.") \
  X(NoResult, "No result.", "Aucun résultat.") \
  X(Unsupported, "This kind of content cannot be opened yet", "Ce type de contenu ne peut pas encore être ouvert") \
  X(SearchFor, "Search:", "Recherche :") \
  X(SearchTitle, "Search a film, a series, an episode", "Rechercher un film, une série, un épisode") \
  X(PlayFromStart, "From the start", "Depuis le début") \
  X(SetupWelcome, "Welcome", "Bienvenue") \
  X(SetupLanguage, "Watch your Jellyfin server on this console. First, your language:", "Votre serveur Jellyfin sur cette console. D'abord, votre langue :") \
  X(SetupServer, "Your server", "Votre serveur") \
  X(SetupSearching, "Looking for Jellyfin servers on your network...", "Recherche des serveurs Jellyfin de votre réseau...") \
  X(SetupFound, "Choose your server, or enter its address.", "Choisissez votre serveur, ou entrez son adresse.") \
  X(SetupNoneFound, "No server answered on your network. Enter its address, as in a web browser.", "Aucun serveur n'a répondu sur votre réseau. Entrez son adresse, comme dans un navigateur.") \
  X(SetupOffline, "The console is not connected. See Settings > Network Settings in the console's menu.", "La console n'est pas connectée. Voir Paramètres > Paramètres réseau dans le menu de la console.") \
  X(SetupType, "Enter an address", "Entrer une adresse") \
  X(SetupTypeHint, "For example jellyfin.example.com or 192.168.1.20:8096", "Par exemple jellyfin.exemple.fr ou 192.168.1.20:8096") \
  X(SetupSearchAgain, "Search again", "Relancer la recherche") \
  X(SetupPlain, "(not encrypted: local network only)", "(non chiffré : réseau local seulement)") \
  X(SetupChecking, "Checking", "Vérification de") \
  X(SetupFailed, "It did not work", "Ça n'a pas marché") \
  X(SetupReach, "Check the address, and that the server is on.", "Vérifiez l'adresse, et que le serveur est allumé.") \
  X(SetupMaybePlain, "This server may not use encryption.", "Ce serveur n'utilise peut-être pas de chiffrement.") \
  X(SetupUsePlain, "Connect without encryption", "Se connecter sans chiffrement") \
  X(SetupSignIn, "Sign in", "Connexion") \
  X(SetupQuickHint, "With a code to enter on your phone or computer. Nothing to type here.", "Avec un code à entrer sur votre téléphone ou ordinateur. Rien à taper ici.") \
  X(SetupPassword, "User name and password", "Nom d'utilisateur et mot de passe") \
  X(SetupPasswordHint, "With the console's keyboard. The password is not kept.", "Avec le clavier de la console. Le mot de passe n'est pas conservé.") \
  X(SetupOther, "Another server", "Un autre serveur") \
  X(SetupCode1, "Open Jellyfin on a phone or a computer.", "Ouvrez Jellyfin sur un téléphone ou un ordinateur.") \
  X(SetupCode2, "In your profile, choose Quick Connect.", "Dans votre profil, choisissez Quick Connect.") \
  X(SetupCode3, "Enter this code.", "Entrez ce code.") \
  X(SetupWaiting, "Waiting for the code...", "En attente du code...") \
  X(SetupReady, "All set", "C'est prêt") \
  X(SetupStart, "Start", "Commencer") \
  X(SetupKeyCross, "open, play, pause", "ouvrir, lire, mettre en pause") \
  X(SetupKeyCircle, "go back, stop a film", "revenir, arrêter un film") \
  X(SetupKeyTriangle, "search; during a film, languages and subtitles", "rechercher ; pendant un film, langues et sous-titres") \
  X(SetupKeyArrows, "move; during a film, 10 seconds back or forward", "se déplacer ; pendant un film, reculer ou avancer de 10 s") \
  X(SetupKeyStart, "settings", "réglages") \
  X(ResumeAt, "Resume at", "Reprendre à") \
  X(HintResume, "Resume", "Reprendre") \
  X(HintPause, "Pause", "Pause") \
  X(HintStop, "Stop", "Stop") \
  X(Yes, "yes", "oui") \
  X(No, "no", "non") \
  X(SkipIntro, "Skip the intro", "Passer l'intro") \
  X(SkipRecap, "Skip the recap", "Passer le résumé") \
  X(SkipCommercial, "Skip the commercials", "Passer la pub") \
  X(SkipPreview, "Skip the preview", "Passer l'aperçu") \
  X(SkipOutro, "Skip the credits", "Passer le générique") \
  X(NextCredits, "Watch the credits", "Voir le générique") \
  X(NextStill, "Still there?", "Toujours là ?") \
  X(OptPlayback, "Playback", "Lecture") \
  X(OptSkipIntro, "Skip intros by itself", "Passer les intros tout seul") \
  X(OptRate, "H.264 without conversion up to", "H.264 sans conversion jusqu'à") \
  X(TooHeavy, "Too heavy for the console or the network: converted by the server", "Trop lourd pour la console ou le réseau : converti par le serveur") \
  X(PlayStart, "Time to start", "Temps de démarrage") \
  X(OptNext, "Play the next episode by itself", "Enchaîner les épisodes") \
  X(HintTracks, "Options", "Options") \
  X(HintChoose, "Choose", "Choisir") \
  X(VidQuality, "Conversion quality", "Qualité des conversions") \
  X(TracksAudio, "Audio", "Audio") \
  X(TracksSubtitles, "Subtitles", "Sous-titres") \
  X(TracksNone, "None", "Aucun") \
  X(TracksConverted, "drawn by the server, slower", "incrustés par le serveur, plus lent") \
  X(TracksQuality, "Quality", "Qualité") \
  X(TracksLoading, "Subtitles are being fetched...", "Récupération des sous-titres...") \
  X(TracksFailed, "Subtitles could not be fetched", "Sous-titres impossibles à récupérer") \
  X(Quality720, "720p, quicker to start", "720p, démarre plus vite") \
  X(HintContinue, "Continue", "Continuer") \
  X(HintOpen, "Open", "Ouvrir") \
  X(HintBack, "Back", "Retour") \
  X(HintHome, "Home", "Accueil") \
  X(HintSearch, "Search", "Rechercher") \
  X(HintSettings, "Settings", "Réglages") \
  X(HintDetails, "Details", "Fiche") \
  X(HintSeason, "Season", "Saison") \
  X(HintRetry, "Try again", "Réessayer") \
  X(HintPage, "Page", "Page") \
  X(ShelfFavorites, "Favourites", "Favoris") \
  X(HintFavorite, "Favourite", "Favori") \
  X(HintUnwatched, "Not watched", "Non vu") \
  X(HintSort, "Sort", "Trier") \
  X(HintClose, "Close", "Fermer") \
  X(SortTitle, "Sort by", "Trier par") \
  X(SortName, "Name", "Nom") \
  X(SortAdded, "Date added", "Date d'ajout") \
  X(SortRating, "Rating", "Note") \
  X(SortRelease, "Release date", "Date de sortie") \
  X(SortRandom, "At random", "Au hasard") \
  X(ShowTitle, "Show", "Afficher") \
  X(ShowUnwatched, "Unwatched only", "Non vus seulement") \
  X(ShowFavorites, "Favourites only", "Favoris seulement") \
  X(GenreTitle, "Genre", "Genre") \
  X(GenreAll, "All", "Tous") \
  X(BtnTriangle, "Triangle", "Triangle")

enum StringId {
#define X(id, en, fr) kStr##id,
  JELLYPS3_STRINGS(X)
#undef X
  kStrCount
};

enum Language { kEnglish, kFrench, kLanguageCount };

const char* tr(Language lang, StringId id);
