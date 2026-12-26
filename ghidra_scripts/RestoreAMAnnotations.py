# Restore annotations exported by ExportAMAnnotations.py; review before saving.
# @category Analysis

import json
from java.util import ArrayList
from ghidra.program.model.listing import CommentType, Function, LocalVariableImpl, ParameterImpl, VariableStorage
from ghidra.program.model.symbol import SourceType


def resolve_type(spec):
	manager = currentProgram.getDataTypeManager()
	if 'pointer' in spec:
		target = spec['pointer']
		return manager.getPointer(resolve_type(target) if target is not None else None, spec['size'])
	result = manager.getDataType(spec['path'])
	if result is None:
		raise Exception('Data type missing: ' + spec['path'])
	return result


def storage(spec):
	return VariableStorage.deserialize(currentProgram, spec['storage'])


def main():
	program = currentProgram
	if program is None:
		raise Exception('Open the reimported program first.')
	src = askFile('Select the exported annotations JSON', 'Restore')
	with open(unicode(src.getAbsolutePath()), 'r') as stream:
		snapshot = json.load(stream)
	if snapshot.get('format') != 1:
		raise Exception('Unsupported snapshot format.')
	source_hash = snapshot.get('sha256')
	target_hash = program.getExecutableSHA256()
	source_language = snapshot.get('language')
	target_language = unicode(program.getLanguageID())
	source_base = snapshot.get('image_base')
	target_base = unicode(program.getImageBase())
	if (not source_hash or not target_hash or source_hash != target_hash or
			source_language != target_language or source_base != target_base):
		raise Exception('Refusing address-based restore: program metadata differs or hash is missing.\n'
						'Snapshot: %s, SHA-256=%s, language=%s, image base=%s\n'
						'Current: %s, SHA-256=%s, language=%s, image base=%s' %
						(snapshot.get('program'), source_hash, source_language, source_base,
						 program.getName(), target_hash, target_language, target_base))
	listing = program.getListing()
	errors = []
	for item in snapshot['functions']:
		monitor.checkCancelled()
		addr = toAddr(item['address'])
		function = listing.getFunctionAt(addr)
		if function is None:
			errors.append('Missing function at ' + item['address'] + '; create it and rerun.')
			continue
		if item['namespace'] != unicode(function.getParentNamespace().getName(True)):
			errors.append('Function namespace differs at ' + item['address'])
			continue
		try:
			if item['name'] is not None and unicode(function.getName()) != item['name']:
				if function.getSymbol().getSource() == SourceType.USER_DEFINED:
					raise Exception('Different user-defined function name already exists')
				function.setName(item['name'], SourceType.USER_DEFINED)
			if item['signature']:
				params = ArrayList()
				for param in item['parameters']:
					if item['custom_storage']:
						p = ParameterImpl(param['name'], resolve_type(param['type']), storage(param), program)
					else:
						p = ParameterImpl(param['name'], resolve_type(param['type']), program)
					p.setComment(param['comment'])
					params.add(p)
				ret = ParameterImpl(None, resolve_type(item['return_type']), program)
				update_type = (Function.FunctionUpdateType.CUSTOM_STORAGE if item['custom_storage']
							   else Function.FunctionUpdateType.DYNAMIC_STORAGE_ALL_PARAMS)
				if item['custom_storage']:
					raise Exception('Custom parameter storage requires manual restoration')
				function.updateFunction(item['calling_convention'], ret, params, update_type,
										False, SourceType.USER_DEFINED)
			for var in item['locals']:
				desired_storage = storage(var)
				candidates = [v for v in function.getLocalVariables()
							  if v.getVariableStorage() == desired_storage and
							  v.getFirstUseOffset() == var['first_use']]
				if candidates:
					existing = candidates[0]
					if (existing.getSource() == SourceType.USER_DEFINED and
							unicode(existing.getName()) != var['name']):
						raise Exception('Conflicting local variable ' + var['name'])
					existing.setDataType(resolve_type(var['type']), SourceType.USER_DEFINED)
					existing.setName(var['name'], SourceType.USER_DEFINED)
					existing.setComment(var['comment'])
				else:
					local = LocalVariableImpl(var['name'], var['first_use'], resolve_type(var['type']),
											  desired_storage, program, SourceType.USER_DEFINED)
					local.setComment(var['comment'])
					function.addLocalVariable(local, SourceType.USER_DEFINED)
		except Exception as exc:
			errors.append('Function %s: %s' % (item['address'], exc))
	table = program.getSymbolTable()
	for item in snapshot['symbols']:
		monitor.checkCancelled()
		try:
			addr = toAddr(item['address'])
			if item['namespace'] != 'Global':
				raise Exception('Non-global namespace requires manual restoration: ' + item['namespace'])
			existing = [s for s in table.getSymbols(addr)
						if unicode(s.getName()) == item['name'] and
						unicode(s.getParentNamespace().getName(True)) == item['namespace']]
			symbol = existing[0] if existing else table.createLabel(addr, item['name'], SourceType.USER_DEFINED)
			if item['primary']:
				primary = table.getPrimarySymbol(addr)
				if (primary is not None and primary.getSource() == SourceType.USER_DEFINED and
						unicode(primary.getName()) != item['name']):
					raise Exception('Different user-defined primary symbol exists')
				symbol.setPrimary()
		except Exception as exc:
			errors.append('Label %s: %s' % (item['address'], exc))
	for item in snapshot['comments']:
		monitor.checkCancelled()
		try:
			addr = toAddr(item['address'])
			kind = CommentType.valueOf(item['kind'])
			old = listing.getComment(kind, addr)
			if old is not None and unicode(old) != item['text']:
				raise Exception('Different comment already exists; not overwriting')
			listing.setComment(addr, kind, item['text'])
		except Exception as exc:
			errors.append('Comment %s (%s): %s' % (item['address'], item['kind'], exc))
	print('Restore finished. No save was requested by this script.')
	if errors:
		print('%d items need attention:' % len(errors))
		for error in errors:
			print('  ' + error)
	else:
		print('No restore errors reported. Review changes before saving.')


main()
