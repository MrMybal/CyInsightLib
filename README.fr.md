<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md">Guide d’intégration</a><br>
      <a href="https://github.com/MrMybal/CyInsightLib">Dépôt</a><br><br>
      <sub>README</sub><br>
      <a href="https://github.com/MrMybal/CyInsightLib/blob/main/README.md">English</a> · <a href="https://github.com/MrMybal/CyInsightLib/blob/main/README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <strong>CyInsightLib</strong><br><sub>C++17 · CPU · GPU · Logs</sub>
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Licence de la bibliothèque</sub><br><a href="https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="https://github.com/MrMybal/CyInsightLib/blob/main/VERSION.fr.md"><strong>0.1.1</strong></a><br><strong>DISTRIBUTION SOURCE</strong></p>
      <p><a href="https://github.com/MrMybal/CyInsightLib/archive/refs/heads/main.zip"><strong>Télécharger les sources</strong></a><br><sub>Windows · Linux · Android</sub></p>
    </td>
  </tr>
</table>

<h1 align="center">CyInsightLib</h1>

Une bibliothèque d'instrumentation C++17 sous MIT pour vos applications et
bibliothèques. Ajoutez portées, compteurs et logs structurés, collectez des
traces lisibles dans CyInsights et affichez les temps en direct dans un éditeur
ou une version de développement.

> **DISTRIBUTION SOURCE · 0.1.1**
>
> Compilez depuis les sources et choisissez le suivi à la compilation. Consultez
> les [notes de version et limites](https://github.com/MrMybal/CyInsightLib/blob/main/VERSION.fr.md).

## Un collecteur pour vos composants

L'application récupère une révision de CyInsightLib depuis GitHub. Ses bibliothèques
lient la même cible et une session pilotée par l'application reçoit leurs événements.
Les DLL/plugins instrumentés utilisent un runtime partagé. Plusieurs processus
peuvent réutiliser une installation de dépendance tout en gardant leurs propres sessions.

Le [guide d'intégration](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md) présente la recette
FetchContent depuis GitHub, les modules partagés et un choix central du mode trace.
Le mode coupé utilise seulement les en-têtes et ne lie pas le runtime. Les
bibliothèques ne créent aucune session et n'ouvrent aucun fichier d'elles-mêmes.

## Fonctionnalités

- Temps de portées et fonctions par RAII, y compris les retours anticipés.
- Compteurs signés et valeurs entières exactes/réelles suivies dans le temps.
- Images, événements, noms de threads et durées GPU fournies par l'appelant.
- Logs avec niveau/catégorie et contenus texte/JSON/binaires propres à l'application.
- Collecteur fichier par défaut, buffers bornés et statistiques en direct par image/portée.
- Implémentation originale : aucune source Unreal, aucun SDK graphique ni dépendance C++ externe.

---

## Installation

Utilisez la [recette GitHub](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md#récupérer-depuis-github)
dans le CMake racine de l'application. La première configuration demande Git
et un accès au dépôt. L'authentification au dépôt privé reste hors des sources.
Un package commun installé est une option hors ligne, détaillée dans le guide.

```cpp
#include <CyInsightLib/Macros.hpp>
void Update() {
    CYI_FUNCTION();
    { CYI_SCOPE("Physics"); /* travail applicatif */ }
    CYI_LOG(Info, "Simulation", "Update completed");
}
```

L'application gère `cyi::Session` et lit les données pour son éditeur/overlay.
Le [guide complet](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md#laisser-lapplication-piloter-la-session)
montre comment conserver le travail applicatif si le suivi est coupé ou échoue.

## Sources, compilation et bibliothèques nécessaires

Prérequis : CMake 3.21+, C++17 et les threads de la plateforme. L'exemple utilise
Ninja. Sous Windows, utilisez une invite développeur Visual Studio et `clang-cl`
ou `cl` ; Linux accepte Clang/GCC. Android utilise NDK Clang. macOS reste non validé.

```sh
git clone https://github.com/MrMybal/CyInsightLib.git
cd CyInsightLib
cmake -S . -B build/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build build/shared
ctest --test-dir build/shared --output-on-failure
cmake --install build/shared --prefix /chemin/deps/cyinsightlib
```

Cibles publiques : `CyInsightLib::CyInsightLib` (runtime), `CyInsightLib::Headers`
(en-têtes seuls, macros coupées par défaut) et `CyInsightLib::Trace` (lecteur
de fichier en flux). `BUILD_SHARED_LIBS=ON` produit la DLL/`.so` commune ; le
runtime est statique par défaut. Alignez ABI et paramètres de runtime entre
modules. Aucune cible C++ n'appelle l'outillage documentaire.

## Manuel

Un manuel anglais/français complet est généré avec **CyDoc 0.2.0**. Téléchargez
le ZIP du dépôt, extrayez-le, puis ouvrez `Documentation/Documentation.html`
avec son dossier `DocData/` complet. La lecture ne demande ni Node.js, ni serveur,
ni réseau. La vue source HTML de GitHub n'exécute pas le lecteur ; le guide
d'intégration ci-dessus est directement lisible sur GitHub.

---

## Licence

CyInsightLib, son collecteur, son lecteur, ses exemples et ses tests sont sous [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE).

| Bibliothèque · source | Licence · texte | Utilisation / périmètre |
|---|---|---|
| CyInsightLib | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE) | Instrumentation C++ et lecture de traces. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/.CyDocBuild/vendor/LICENSE) | Génération facultative du manuel et lecteur exporté ; aucune liaison au runtime C++. |
| marked, PrismJS | [Notices incluses](https://github.com/MrMybal/CyInsightLib/tree/main/Documentation/DocData/licenses) | Génération Markdown/coloration syntaxique. |
| esbuild | [Notice MIT incluse](https://github.com/MrMybal/CyInsightLib/blob/main/Documentation/DocData/licenses/esbuild.txt) | Outillage de compilation documentaire. |

Conservez les notices complètes lors de la distribution du manuel généré.

## Références

- [Guide d'intégration](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.md)
- [Exemple à deux bibliothèques](https://github.com/MrMybal/CyInsightLib/tree/main/examples/multi_module)
- [Format du fichier](https://github.com/MrMybal/CyInsightLib/blob/main/FORMAT.md)
- [Suivi des problèmes](https://github.com/MrMybal/CyInsightLib/issues)
