#pragma once

#include "edit_project.h"
#include <QDir>
#include <optional>

bool validTemplateStyle(const QJsonObject& style);
bool validTemplateRender(const QJsonObject& render);
bool applyStudioTemplate(EditProject& project, const QJsonObject& settings, const QDir& base, QString& error);
QJsonObject captureStudioTemplate(const EditProject& project, int selection, bool includeCaption);
void applyTemplateFraming(EditClip& clip, const QJsonObject& style);
void applyTemplateCaption(EditClip& clip, const ProjectCanvas& canvas, const QJsonObject& style);
std::optional<EditClip> templateTitleFor(const EditProject& project, const EditClip& video);
int studioTemplateQuality(const QString& name);
