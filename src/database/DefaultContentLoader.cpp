/*╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌
 * database/DefaultContentLoader.cpp is part of Brewtarget, and is copyright the following authors 2021-2026:
 *   • Matt Young <mfsy@yahoo.com>
 *   • Rodrigo F Andreoli <rodrigoandriollo@gmail.com>
 *
 * Brewtarget is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * Brewtarget is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with this program.  If not, see
 * <http://www.gnu.org/licenses/>.
 ╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌*/
#include "database/DefaultContentLoader.h"

#include <memory>

#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSplashScreen>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVBoxLayout>

#include "Application.h"
#include "config.h"
#include "database/DatabaseSchemaHelper.h"
#include "database/ObjectStoreWrapper.h"
#include "model/Folder.h"
#include "model/Recipe.h"
#include "serialization/ImportExport.h"

namespace {
   char const * const FOLDER_PATH_FOR_SUPPLIED_RECIPES = CONFIG_APPLICATION_NAME_LC;
   QString const importFolderPath{"New ⭐"};

   // The splash itself stays on top. Make the progress window its transient child during startup.
   QWidget * splashScreen() {
      for (auto * widget : QApplication::topLevelWidgets()) {
         if (qobject_cast<QSplashScreen *>(widget) && widget->isVisible()) {
            return widget;
         }
      }
      return nullptr;
   }

   class ImportProgressDialog : public QDialog {
   public:
      explicit ImportProgressDialog(int total) :
         QDialog{splashScreen(), Qt::WindowStaysOnTopHint},
         status{new QLabel{this}},
         fileName{new QLabel{this}},
         progress{new QProgressBar{this}},
         details{new QPlainTextEdit{this}},
         buttons{new QDialogButtonBox{QDialogButtonBox::Close, this}} {
         this->setWindowTitle(QObject::tr("Importing default content"));
         this->setModal(true);
         this->setMinimumWidth(420);
         this->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
         this->status->setWordWrap(true);
         this->fileName->setWordWrap(true);
         this->fileName->setTextFormat(Qt::PlainText);
         this->progress->setRange(0, total);
         this->progress->setValue(0);
         this->details->setReadOnly(true);
         this->details->hide();
         this->toggleDetails = this->buttons->addButton(QObject::tr("Show details"), QDialogButtonBox::ActionRole);
         this->toggleDetails->setCheckable(true);
         this->toggleDetails->hide();
         this->buttons->button(QDialogButtonBox::Close)->setEnabled(false);

         auto * layout = new QVBoxLayout{this};
         layout->addWidget(this->status);
         layout->addWidget(this->fileName);
         layout->addWidget(this->progress);
         layout->addWidget(this->details);
         layout->addWidget(this->buttons);
         connect(this->buttons, &QDialogButtonBox::rejected, this, [this]() { this->reject(); });
         connect(this->toggleDetails, &QPushButton::toggled, this, [this](bool visible) {
            this->details->setVisible(visible);
            this->toggleDetails->setText(visible ? QObject::tr("Hide details") : QObject::tr("Show details"));
            this->adjustSize();
         });
      }

      void importing(int number, QString const & name) {
         this->status->setText(QObject::tr("Importing file %1 of %2").arg(number).arg(this->progress->maximum()));
         this->fileName->setText(name);
         this->fileName->show();
         this->show();
         this->raise();
         QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
      }

      void fileFinished(int number) {
         this->progress->setValue(number);
      }

      void finalizing() {
         this->status->setText(QObject::tr("Finalizing"));
         this->fileName->hide();
         QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
      }

      void showSummary(bool succeeded, int imported, QStringList const & reports) {
         this->setWindowTitle(succeeded ? QObject::tr("Default content updated") :
                                          QObject::tr("Default content update incomplete"));
         int const total = this->progress->maximum();
         QString const summary = succeeded
            ? (total == 1
                  ? QObject::tr("Default content updated — %1 of 1 file imported").arg(imported)
                  : QObject::tr("Default content updated — %1 of %2 files imported").arg(imported).arg(total))
            : (total == 1
                  ? QObject::tr("Default content update incomplete — %1 of 1 file imported").arg(imported)
                  : QObject::tr("Default content update incomplete — %1 of %2 files imported").arg(imported).arg(total));
         this->status->setText(summary);
         this->fileName->hide();
         this->details->setPlainText(reports.join("\n\n"));
         this->toggleDetails->show();
         this->toggleDetails->setChecked(!succeeded);
         this->buttons->button(QDialogButtonBox::Close)->setEnabled(true);
         this->buttons->button(QDialogButtonBox::Close)->setFocus();
         this->raise();
         this->exec();
      }

      void reject() override {
         // Importers also process Qt events. Ignore Escape and window-manager close requests until the summary.
         if (this->buttons->button(QDialogButtonBox::Close)->isEnabled()) {
            QDialog::reject();
         }
      }

   private:
      QLabel * status;
      QLabel * fileName;
      QProgressBar * progress;
      QPlainTextEdit * details;
      QDialogButtonBox * buttons;
      QPushButton * toggleDetails = nullptr;
   };

   // Recipes supplied in "New ⭐/default" belong in the application's top-level recipe folder.
   bool organizeExampleRecipes(QSqlDatabase & db) {
      QString const path = FolderCommon::joinPaths(importFolderPath, "default");
      auto * source = Folder<Recipe>::get(path);
      if (!source) {
         return true;
      }

      auto const recipes = source->children<Recipe>();
      if (!recipes.isEmpty()) {
         Folder<Recipe>::ensure(FOLDER_PATH_FOR_SUPPLIED_RECIPES);
         auto const * destination = Folder<Recipe>::get(FOLDER_PATH_FOR_SUPPLIED_RECIPES);
         if (!destination) {
            return false;
         }
         for (auto const & recipe : recipes) {
            recipe->setContainedInFolderId(destination->key());
         }

         // The setter updates the in-memory object even when its database write fails. Keep the source folder
         // for the next startup if any of the recipes are still there on disk.
         QSqlQuery remaining{db};
         remaining.prepare("SELECT COUNT(*) FROM recipe WHERE contained_in_folder_id = ?");
         remaining.addBindValue(source->key());
         if (!remaining.exec() || !remaining.next() || remaining.value(0).toInt() != 0) {
            return false;
         }
      }

      for (auto * folder : {source, Folder<Recipe>::get(importFolderPath)}) {
         if (folder && folder->empty()) {
            int const id = folder->key();
            ObjectStoreWrapper::hardDelete(*folder);
            if (ObjectStoreWrapper::contains<Folder<Recipe>>(id)) {
               return false;
            }
         }
      }
      return true;
   }

   DefaultContentLoader::UpdateResult importPendingContent(QSqlDatabase & db,
                                                           int alreadyLoaded,
                                                           QDir const & dir) {
      int const total = DefaultContentLoader::availableContentVersion - alreadyLoaded;
      std::unique_ptr<ImportProgressDialog> dialog;
      if (Application::isInteractive() && !Application::isScreenshotMode()) {
         dialog = std::make_unique<ImportProgressDialog>(total);
      }

      int imported = 0;
      QStringList reports;
      for (int number = 1; number <= total; ++number) {
         QString const pattern = QString{"DefaultContent%1-*"}.arg(alreadyLoaded + number, 3, 10, QChar{'0'});
         QStringList const matches = dir.entryList({pattern}, QDir::Files);
         QString const name = matches.size() == 1 ? matches.first() : pattern;
         if (dialog) {
            dialog->importing(number, name);
         }

         if (matches.size() == 1) {
            auto const result = ImportExport::importFromFile(importFolderPath, dir.absoluteFilePath(name));
            QString const heading = result.succeeded ? name : QObject::tr("Failed to import %1").arg(name);
            reports << heading + "\n" + result.report;
            if (result.succeeded) {
               ++imported;
            }
         } else {
            reports << QObject::tr("Error matching %1 file pattern in %2 directory").arg(pattern, dir.absolutePath());
         }

         if (dialog) {
            dialog->fileFinished(number);
         }
      }

      bool succeeded = imported == total;
      if (succeeded) {
         if (dialog) {
            dialog->finalizing();
         }
         QString failure = QObject::tr("Could not organize the example recipes.");
         try {
            succeeded = organizeExampleRecipes(db);
            if (succeeded) {
               failure = QObject::tr("Could not save the default content version.");
               succeeded = DatabaseSchemaHelper::setDefaultContentVersionFromDb(db,
                                                                                DefaultContentLoader::availableContentVersion);
            }
         } catch (std::exception const & e) {
            succeeded = false;
            failure += "\n" + QString::fromUtf8(e.what());
         }
         if (!succeeded) {
            reports << failure;
         }
      }

      if (succeeded) {
         qDebug().noquote() << Q_FUNC_INFO << reports.join("\n\n");
      } else {
         qCritical().noquote() << Q_FUNC_INFO << reports.join("\n\n");
      }
      if (dialog) {
         dialog->showSummary(succeeded, imported, reports);
      }
      return succeeded ? DefaultContentLoader::UpdateResult::Succeeded : DefaultContentLoader::UpdateResult::Failed;
   }

}

int constexpr DefaultContentLoader::availableContentVersion = 6;

DefaultContentLoader::UpdateResult DefaultContentLoader::updateContentIfNecessary(QSqlDatabase & db,
                                                                                   QDir const & contentDir) {
   //
   // Note that it's a coding error to call this function before the DB schema has been updated to whatever the most
   // current version is.  This is because all the various bits of code that we use to import data will be assuming
   // the DB schema is up-to-date.
   //
   // It's quick to check here, so it doesn't hurt.
   //
   int const dbSchemaVersion = DatabaseSchemaHelper::schemaVersion(db);
   Q_ASSERT(dbSchemaVersion == DatabaseSchemaHelper::latestVersion);

   //
   // In older versions of the software, default data was copied from a SQLite database file (default_db.sqlite) into
   // the user's database (which could be SQLite or PostgreSQL), and special tables (bt_hop, bt_fermentable, etc) kept
   // track of which records in the user's database had been copies from the default database.  This served two
   // purposes.  One was to know which default records were present in the user's database, so we could copy across any
   // new ones when the default data set is augmented.  The other was to allow us to attempt to modify the user's
   // records when corresponding records in the default data set were changed (typically to make corrections).  However,
   // it's risky to modify the user's existing data because you might overwrite changes they've made themselves since
   // the record was imported.  So we stopped trying to do that, and used the special tables just to track which default
   // records had and hadn't yet been imported.
   //
   // The next step was to move the default data a single BeerXML file which, besides simplifying the data import, had a
   // couple of advantages:
   //    - Being a text rather than a binary format, it's much easier in the source code repository to make (and
   //      see) changes to default data.
   //    - Our XML import code already does duplicate detection, so don't need the special tracking tables any more.
   //      We just try to import all the default data, and any records that the user already has will be skipped
   //      over.
   //
   // The plan was then to convert this to BeerJSON once we had support for that (which we now do).  However, there are
   // a couple of downsides to this approach:
   //    - As we add data over time, using a single default data file starts to become cumbersome to maintain.
   //    - Although BeerJSON is generally "better" than BeerXML, there are different nuances to both formats (eg BeerXML
   //      includes Equipment in a Recipe, where as BeerJSON does not).  Where we have source data in one format, it's
   //      better to retain it in that format than convert it.
   //
   // So, now we load a sequence of "default content" files, each of which can be BeerXML, BeerJSON or dotBeer.  Each
   // filename begins "DefaultContentNNN-" where NNN is a unique three-digit number from a sequence starting 001.  So,
   // eg, we can have:
   //    DefaultContent001-OriginalBtContent.xml
   //    DefaultContent002-BJCP_2021_Styles.json
   //    DefaultContent003-Yeasts.json
   //    DefaultContent004-MoreYeasts.json
   //    DefaultContent005-Fermentables-Recipes.beer
   //    DefaultContent006-MashAndWaterProfiles.beer
   //    etc
   //
   // *******************************************************************************************************
   // * NOTE that when a new DefaultContentNNN- is added, there are changes to make to the following files: *
   // *    meson.build                                                                                      *
   // *    CMakeLists.txt                                                                                   *
   // *******************************************************************************************************
   //
   // We store in the DB settings table what file number we've already reached.
   //
   int const defaultContentAlreadyLoaded = DatabaseSchemaHelper::getDefaultContentVersionFromDb(db);
   if (defaultContentAlreadyLoaded < 0) {
      qWarning() << Q_FUNC_INFO << "Could not read default_content column from settings table";
      if (Application::isInteractive() && !Application::isScreenshotMode()) {
         QMessageBox::critical(splashScreen(), QObject::tr("Default content update incomplete"),
                               QObject::tr("Could not read the default content version."));
      }
      return DefaultContentLoader::UpdateResult::Failed;
   }

   qInfo() <<
      Q_FUNC_INFO << "availableContentVersion:" << DefaultContentLoader::availableContentVersion <<
      ", defaultContentAlreadyLoaded:" << defaultContentAlreadyLoaded;

   //
   // When generating screenshots for the manual, we always want the default content, and there is no-one to ask
   //
   if ((!Application::isInteractive() && !Application::isScreenshotMode()) ||
       defaultContentAlreadyLoaded >= DefaultContentLoader::availableContentVersion) {
      return DefaultContentLoader::UpdateResult::NothingToDo;
   }

   if (Application::isScreenshotMode() ||
       QMessageBox::question(nullptr,
                             QObject::tr("Merge Database"),
                             QObject::tr("New ingredients etc are available. Would you like to add them to your database?"),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::Yes) == QMessageBox::Yes) {
      return importPendingContent(db, defaultContentAlreadyLoaded, contentDir);
   }

   //
   // The user didn't want to load the new content.  Some users will never want this content, so we should allow
   // them not to have to get asked about it every time they run the application.
   //
   // This is akin to what we do in Application::checkAgainstLatestRelease
   //
   if (QMessageBox::question(nullptr,
                             QObject::tr("New Data"),
                             QObject::tr("Stop bothering you about new data?"),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::Yes) == QMessageBox::Yes) {
      //
      // The easiest way to stop further reminders about loading the new data is simply to pretend we already loaded it.
      //
      // As with Application::checkAgainstLatestRelease, this will suppress the reminders until newer data is available.
      // However, unlike with an upgrade, we won't "catch up" on the skipped data if the user later loads a newer set of
      // default data.  (This shouldn't matter as (a) the default data sets are independent and (b) the data sets can be
      // loaded manually.)
      //
      // For example, suppose defaultContentAlreadyLoaded is 2 and DefaultContentLoader::availableContentVersion is 3,
      // and the user doesn't want to take default data set #3.  We set defaultContentAlreadyLoaded to 3 and there are
      // no more reminders, until a later date when DefaultContentLoader::availableContentVersion becomes 4.  At that
      // point, starting the application will again give a prompt about loading in new default data.  The user can
      // refuse (and optionally suppress the reminders in the same way as before) or accept, in which case default data
      // set #4 will be loaded.  But data set #3 will not have been loaded (and never will be by this function).
      //
      //
      bool const succeeded = DatabaseSchemaHelper::setDefaultContentVersionFromDb(
         db,
         DefaultContentLoader::availableContentVersion
      );
      if (!succeeded) {
         // Not a lot we can do here, but at least log a message so the user can know why their request to suppress
         // "Do you want new data" messages was not honoured.
         qCritical() << Q_FUNC_INFO << "Could not update default content version";
      }
   }

   return DefaultContentLoader::UpdateResult::NothingToDo;
}