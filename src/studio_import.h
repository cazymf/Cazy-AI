#pragma once

#include "edit_project.h"

bool importStudioProject(const QString& path, EditProject& project, QStringList& notes, QString& error);
