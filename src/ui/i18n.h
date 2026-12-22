#pragma once

#define JELLYPS3_STRINGS(X)                                                                    \
  X(Tagline, "Bring Jellyfin to your PlayStation 3", "Jellyfin sur votre PlayStation 3")       \
  X(TabSystem, "System", "Système")                                                            \
  X(TabNetwork, "Network", "Réseau")                                                          \
  X(TabStorage, "Storage", "Stockage")                                                         \
  X(TabPad, "Controller", "Manette")                                                           \
  X(TabAbout, "Project status", "État du projet")                                              \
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
  X(AboutNow, "Working in this version", "Fonctionnel dans cette version")                     \
  X(AboutNow1, "Interface, controller, storage, settings", "Interface, manette, stockage, réglages") \
  X(AboutNow2, "Encrypted connection to a server", "Connexion chiffrée à un serveur")          \
  X(AboutNext, "Not available yet", "Pas encore disponible")                                   \
  X(AboutNext2, "Jellyfin sign-in", "Connexion à Jellyfin")                                    \
  X(AboutNext3, "Media library", "Bibliothèque multimédia")                                    \
  X(AboutNext4, "Video playback", "Lecture vidéo")                                             \
  X(AboutLegal, "Free software, GPL-3.0-or-later. Not affiliated with Jellyfin or Sony.",      \
    "Logiciel libre, GPL-3.0-or-later. Sans lien avec Jellyfin ni Sony.")                      \
  X(HintTabs, "Change tab", "Changer d'onglet")                                                \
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
  X(NetJellyfin, "Jellyfin server found", "Serveur Jellyfin trouvé")                           \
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
  X(BtnCross, "Cross", "Croix")                                                                \
  X(BtnTriangle, "Triangle", "Triangle")

enum StringId {
#define X(id, en, fr) kStr##id,
  JELLYPS3_STRINGS(X)
#undef X
  kStrCount
};

enum Language { kEnglish, kFrench, kLanguageCount };

const char* tr(Language lang, StringId id);
