import doc_globals

import re

from enums import DefType, defTypeNames
from namespace_info import NamespaceInfo

class DocDef:
  def __init__(self):
    self.type = None
    self.title = None
    self.description = None
    self.deprecated = None
    self.namespace = None

  def get_title(self):
    if DefType.is_field(self.type) or self.type == DefType.METHOD:
      namespace = self.namespace
      return namespace + "." + self.title
    return self.title

  def get_name_for_html(self):
    return self.get_title().replace('.', '_')

  def get_href(self):
    return "Reference_" + defTypeNames[self.type][0] + "_" + self.get_name_for_html()

  def get_existing(doc_def):
    group = doc_globals.lists[doc_def.type.value]
    for existing in group.doc_list:
      if existing.title == doc_def.title and existing.type == doc_def.type and existing.namespace == doc_def.namespace:
        return existing

    return None

  def add(doc_def):
    # Skip anything that was already documented by a previous input
    if doc_def.get_href() in doc_globals.previous_hrefs:
      # Update description and deprecated text of the existing DocDef
      existing_doc_def = DocDef.get_existing(doc_def)
      if existing_doc_def is not None:
        existing_doc_def.description = doc_def.description
        existing_doc_def.deprecated = doc_def.deprecated
      return

    doc_globals.hrefs.add(doc_def.get_href())
    doc_globals.href[doc_def.get_title()] = doc_def.get_href()

    group = doc_globals.lists[doc_def.type.value]
    group.doc_list.append(doc_def)
    group.count += 1

    NamespaceInfo.add_for_doc_def(group, doc_def)

    if DefType.is_field(doc_def.type):
      doc_globals.lists[DefType.FUNCTION.value].add_namespace(doc_def)

    if DefType.is_descriptive(doc_def.type):
      doc_globals.descriptions[doc_def.title] = doc_def

  def find_description(title):
    if title in doc_globals.descriptions:
      return doc_globals.descriptions[title]

    return None

class ParamDef:
  DEFAULT_PATTERN = r'\(default:\s*`([^`]+)`\)'

  def __init__(self, text, optional):
    self.text = text
    self.label = text[0:text.find('(')].strip()
    self.description = text[text.find(':')+1:].strip()
    self.type = re.search(r'\((.+?)\)', text[0:text.find(':')]).group(1)
    self.default_value = None
    self.optional = optional

    match = re.search(self.DEFAULT_PATTERN, self.description)
    if match:
      self.default_value = match.group(1)
      self.description = re.sub(self.DEFAULT_PATTERN, '', self.description)

class FunctionDef(DocDef):
  def __init__(self):
    super().__init__()

    self.type = DefType.FUNCTION
    self.params = []
    self.returns = None
    self.return_type = "void"

class EnumDef(DocDef):
  def __init__(self):
    super().__init__()

    self.type = DefType.ENUM
    self.prefix = None

class ConstantDef(DocDef):
  def __init__(self):
    super().__init__()

    self.type = DefType.CONSTANT
    self.value_type = None

class FieldDef(ConstantDef):
  def __init__(self):
    super().__init__()

    self.type = DefType.FIELD
    self.default_value = None
