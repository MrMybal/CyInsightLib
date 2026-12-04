# CyInsightLib 0.1.1

Distribution source. La bibliothèque est en version 0.1.1 ; compilez les cibles C++ depuis les sources.

## Nouveautés de la 0.1.1

- Sites créés à l'exécution et dédupliqués pour les fonctions de scripts et le code généré.
- Portées explicites `ScopeBegin` / `ScopeEnd`, hors des blocs lexicaux C++.
- Pistes logiques pour coroutines et fibres, temps suspendus et diagnostics d'erreurs de portée.
- Format de trace 1.1 et exemple de mini VM de script dans `examples/ScriptVm.cpp`.

Créez les sites dynamiques et les pistes pendant la préparation : ces API peuvent
allouer ou verrouiller. L'émission des portées conserve son chemin sans allocation
ni verrou. Recompilez les modules avec les mêmes en-têtes et le même runtime ;
la compatibilité ABI binaire n'est pas promise. Le lecteur accepte toujours le
format 1.0 ; les anciens lecteurs ignorent les extensions 1.1 et n'affichent pas
les nouvelles données de pistes et de suspension.

## Contenu

- Instrumentation C++17, traces extensibles et statistiques en direct.
- Runtime partagé entre application et bibliothèques ; cible d’en-têtes seuls pour couper le suivi.
- Guide GitHub, exemple à deux modules et manuel bilingue généré avec CyDoc 0.2.0.

## Limites

- macOS n’a pas été compilé ou exécuté. Les exécutables Android n’ont pas été validés sur appareil.
- Les requêtes et la calibration GPU appartiennent à l’appelant ; l’exemple utilise des temps synthétiques.
- Une session par runtime/processus ; ABI compatibles entre modules. Gardez le runtime chargé pendant tout l'enregistrement.
- Les problèmes signalés sont suivis dans la liste des issues GitHub.

[Problèmes](https://github.com/MrMybal/CyInsightLib/issues) · [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE)
