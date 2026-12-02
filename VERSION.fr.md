# CyInsightLib 0.1.0

Distribution source. La bibliothèque est en version 0.1.0 ; compilez les cibles C++ depuis les sources.

## Contenu

- Instrumentation C++17, traces extensibles et statistiques en direct.
- Runtime partagé entre application et bibliothèques ; cible d’en-têtes seuls pour couper le suivi.
- Guide GitHub, exemple à deux modules et manuel bilingue généré avec CyDoc 0.2.0.

## Limites

- macOS n’a pas été compilé ou exécuté. Les exécutables Android n’ont pas été validés sur appareil.
- Les requêtes et la calibration GPU appartiennent à l’appelant ; l’exemple utilise des temps synthétiques.
- Une session par runtime/processus ; ABI compatibles entre modules. Pas de protocole de rechargement à chaud.
- Les problèmes signalés sont suivis dans la liste des issues GitHub.

[Problèmes](https://github.com/MrMybal/CyInsightLib/issues) · [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE)
